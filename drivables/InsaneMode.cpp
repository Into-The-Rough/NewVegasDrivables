#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/InsaneMode.h"
#include "drivables/Config.h"
#include "drivables/DriveBy.h"
#include "drivables/Horde.h"
#include "drivables/HordeChallenge.h"
#include "drivables/Log.h"
#include "drivables/NativeOwnership.h"
#include "drivables/Racing.h"
#include "drivables/RideApi.h"
#include "drivables/RideCrews.h"
#include "drivables/SceneApi.h"
#include "drivables/SessionLimits.h"
#include "drivables/SpawnSafety.h"
#include "drivables/Traffic.h"
#include "drivables/TrafficLeftovers.h"
#include "drivables/VehicleCombat.h"
#include "drivables/VehicleProfiles.h"
#include "dynamics/InsaneModePolicy.h"
#include <cmath>
#include <cstdlib>
#include <vector>
#include <Windows.h>

namespace Drivables::InsaneMode {
	using namespace InsaneModePolicy;

	constexpr float kPi = 3.14159265f;
	constexpr UInt32 kActorScanCap = 512;

	struct Slot {
		UInt32 vehID = 0;
		UInt32 driverID = 0;
		UInt32 crew[RideCrews::kSeats] = {};
		UInt32 targetID = 0;
		UInt32 seed = 0;
		float retargetTimer = 0;
		bool air = false;
		bool footCombat = false;
	};

	static bool s_active = false;
	static bool s_updating = false;
	static UInt32 s_epoch = 1;
	static UInt32 s_rng = 0x494E5331;
	static float s_clock = 0;
	static float s_spawnTimer = 0;
	static Slot s_slots[kMaxAiSessions];

	static UInt32 s_poolHash = 0;
	static std::vector<UInt32> s_tiers[4];
	static UInt32 s_recent[kRecentHistory] = {};
	static UInt32 s_recentCursor = 0;
	static std::vector<UInt32> s_drivers;
	static bool s_driversResolved = false;

	static UInt32 NextRng()
	{
		s_rng = s_rng * 1664525u + 1013904223u;
		return s_rng;
	}

	static float RandUnit()
	{
		return (float)(NextRng() & 0xFFFFu) / 65535.0f;
	}

	static TESObjectREFR* ResolveRef(UInt32 id)
	{
		if (!id) return nullptr;
		TESForm* form = LookupForm(id);
		return form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR) ? (TESObjectREFR*)form : nullptr;
	}

	static bool AliveActor(TESObjectREFR* ref)
	{
		if (!ref || !ref->IsActor() || !ref->parentCell || ref->IsDeleted() || ref->GetDisabled()) return false;
		return !((Actor*)ref)->GetDead();
	}

	static bool AliveVehicle(UInt32 vehID)
	{
		TESObjectREFR* ref = ResolveRef(vehID);
		if (!ref || !ref->parentCell || ref->IsDeleted() || ref->GetDisabled()) return false;
		return !VehicleWrecked(vehID);
	}

	static float Dist2(const NiVector3& a, const NiVector3& b)
	{
		float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
		return dx * dx + dy * dy + dz * dz;
	}

	static void RefreshPools()
	{
		UInt32 hash = VehicleProfiles::Hash();
		if (hash != s_poolHash) {
			s_poolHash = hash;
			for (auto& tier : s_tiers) tier.clear();
			for (const auto& entry : VehicleProfiles::Entries()) {
				const Config& c = entry.cfg;
				if (!entry.formID || !LookupForm(entry.formID)) continue;
				VehicleTraits traits;
				traits.vtol = IsVtolAircraft(c);
				traits.fixedWing = c.fixedWing != 0;
				traits.boat = c.boat != 0;
				traits.livingMount = c.livingMount != 0;
				traits.hopper = c.hopper != 0;
				traits.deckPropulsion = c.deckPropulsion != 0;
				traits.balloon = c.balloon != 0;
				traits.trailer = c.trailer != 0;
				traits.tank = c.tracked != 0;
				traits.monsterTruck = c.monsterTruck != 0;
				traits.industrialMachine = c.industrialMachine != 0;
				traits.bicycle = c.bicycle != 0;
				traits.motorcycle = c.motorcycle != 0;
				traits.hoverBike = c.hoverBike != 0;
				traits.wheelchair = c.humanPowered && !c.bicycle && !c.deckPropulsion;
				traits.unicycle = c.bicycle && c.directDrive != 0;
				traits.topSpeed = c.topSpeed;
				traits.mass = c.mass;
				Tier tier = ClassifyVehicle(traits);
				if (tier < Tier::Count) s_tiers[(UInt32)tier].push_back(entry.formID);
			}
			Log("insane mode: vehicle pools fast %u heavy %u air %u comedy %u",
				(UInt32)s_tiers[0].size(), (UInt32)s_tiers[1].size(),
				(UInt32)s_tiers[2].size(), (UInt32)s_tiers[3].size());
		}
		if (!s_driversResolved) {
			s_driversResolved = true;
			s_drivers.clear();
			Traffic::ResolveDrivers("EncFiendGun,0017B586,EncViperGun,EncJackalGun", s_drivers);
			if (s_drivers.empty()) {
				if (UInt32 fallback = Traffic::RandomDriverBase()) s_drivers.push_back(fallback);
			}
			Log("insane mode: %u hostile driver bases resolved", (UInt32)s_drivers.size());
		}
	}

	static int FindSlotByVehicle(UInt32 vehID)
	{
		if (!vehID) return -1;
		for (int i = 0; i < (int)kMaxAiSessions; ++i)
			if (s_slots[i].vehID == vehID) return i;
		return -1;
	}

	static int FindSlotByActor(UInt32 actorID)
	{
		if (!actorID) return -1;
		for (int i = 0; i < (int)kMaxAiSessions; ++i) {
			const Slot& s = s_slots[i];
			if (!s.vehID) continue;
			if (s.driverID == actorID) return i;
			for (UInt32 c = 0; c < RideCrews::kSeats; ++c)
				if (s.crew[c] == actorID) return i;
		}
		return -1;
	}

	static void RetireRef(UInt32 refID, bool vehicle, UInt32 partner)
	{
		if (!refID) return;
		if (!vehicle) {
			if (TESObjectREFR* ref = ResolveRef(refID); ref && ref->IsActor()) {
				Actor* actor = (Actor*)ref;
				if (actor->isInCombat || actor->combatTarget) actor->StopCombat(nullptr);
			}
		}
		TrafficLeftovers::Add(refID, TrafficLeftovers::kRetiree, vehicle, partner);
		TrafficLeftovers::NoteBlocking(refID);
	}

	static void ReleaseSlot(int index)
	{
		if (index < 0 || index >= (int)kMaxAiSessions || !s_slots[index].vehID) return;
		Slot snap = s_slots[index];
		UInt32 crew[RideCrews::kSeats] = {};
		RideCrews::Members(snap.vehID, crew);
		s_slots[index] = Slot();
		DriveBy::Forget(snap.vehID);
		if (RideStateForVehicle(snap.vehID) != kState_None)
			StopRideByVehicle(snap.vehID, false);
		RideCrews::Leave(snap.vehID, TrafficLeftovers::kRetiree);
		RetireRef(snap.vehID, true, snap.driverID);
		RetireRef(snap.driverID, false, snap.vehID);
		for (UInt32 c = 0; c < RideCrews::kSeats; ++c) {
			UInt32 member = crew[c] ? crew[c] : snap.crew[c];
			if (member) RetireRef(member, false, snap.vehID);
		}
	}

	static UInt32 PickTarget(int selfIndex, PlayerCharacter* pc)
	{
		const Slot& self = s_slots[selfIndex];
		TESObjectREFR* selfVeh = ResolveRef(self.vehID);
		if (!selfVeh) return 0;

		UInt32 playerTarget = 0;
		if (pc && AliveActor(pc)) {
			UInt32 playerVeh = GetPlayerVehicle();
			playerTarget = playerVeh && AliveVehicle(playerVeh) ? playerVeh : pc->refID;
		}

		UInt32 rivals[kMaxAiSessions];
		UInt32 rivalCount = 0;
		for (int i = 0; i < (int)kMaxAiSessions; ++i) {
			if (i == selfIndex || !s_slots[i].vehID) continue;
			if (!AliveVehicle(s_slots[i].vehID)) continue;
			rivals[rivalCount++] = s_slots[i].vehID;
		}

		UInt32 npcs[32];
		UInt32 npcCount = 0;
		float reach2 = kTargetScanReach * kTargetScanReach;
		if (ProcessManager* pm = ProcessManager::Get()) {
			UInt32 walked = 0;
			for (auto node = pm->highActors.Head(); node && walked++ < kActorScanCap && npcCount < 32; node = node->next) {
				Actor* actor = node->data;
				if (!actor || actor == pc || !AliveActor(actor)) continue;
				if (IsCombatSurrogate(actor->refID) || FindSlotByActor(actor->refID) == selfIndex) continue;
				if (Dist2(actor->position, selfVeh->position) > reach2) continue;
				UInt32 mounted = ActorVehicle(actor->refID);
				if (mounted == self.vehID) continue;
				npcs[npcCount++] = mounted ? mounted : actor->refID;
			}
		}

		TargetKind kind = PickTargetKind(NextRng(), playerTarget != 0, rivalCount > 0, npcCount > 0);
		if (kind == TargetKind::Player) return playerTarget;
		if (kind == TargetKind::Rival && rivalCount) return rivals[NextRng() % rivalCount];
		if (kind == TargetKind::Npc && npcCount) return npcs[NextRng() % npcCount];
		return playerTarget;
	}

	static bool TargetStillLive(UInt32 targetID, const NiVector3& from)
	{
		TESObjectREFR* ref = ResolveRef(targetID);
		if (!ref || !ref->parentCell || ref->IsDeleted() || ref->GetDisabled()) return false;
		if (ref->IsActor() && ((Actor*)ref)->GetDead()) return false;
		if (!ref->IsActor() && VehicleWrecked(targetID)) return false;
		return Dist2(ref->position, from) <= kRecycleDistance * kRecycleDistance;
	}

	static void AttemptSpawn(PlayerCharacter* pc)
	{
		int freeSlot = -1;
		UInt32 active = 0;
		UInt32 airActive = 0;
		for (int i = 0; i < (int)kMaxAiSessions; ++i) {
			if (!s_slots[i].vehID) {
				if (freeSlot < 0) freeSlot = i;
			} else {
				++active;
				if (s_slots[i].air) ++airActive;
			}
		}
		if (freeSlot < 0 || active >= kMaxActive || !Traffic::SessionBudget()) return;
		RefreshPools();
		if (s_drivers.empty()) return;

		bool available[4] = {
			!s_tiers[0].empty(),
			!s_tiers[1].empty(),
			!s_tiers[2].empty(),
			!s_tiers[3].empty()};
		Tier tier = PickTier(NextRng(), airActive, available);
		if (tier >= Tier::Count) return;
		const auto& list = s_tiers[(UInt32)tier];
		UInt32 vehFormID = list[NextRng() % list.size()];
		//pick a form not in recent spawns so the same vehicle does not repeat back-to-back
		if (list.size() > 1) {
			for (UInt32 attempt = 0; attempt < 8; ++attempt) {
				UInt32 candidate = list[NextRng() % list.size()];
				bool recent = false;
				for (UInt32 r = 0; r < kRecentHistory; ++r)
					if (s_recent[r] == candidate) {
						recent = true;
						break;
					}
				if (!recent) {
					vehFormID = candidate;
					break;
				}
			}
		}
		TESForm* vehBase = LookupForm(vehFormID);
		TESForm* driverBase = LookupForm(s_drivers[NextRng() % s_drivers.size()]);
		if (!vehBase || !driverBase) return;

		bool air = tier == Tier::Air;
		float reach = air ? kAirSpawnReach : kGroundSpawnReach;
		NiVector3 at = {};
		float bearing = 0;
		if (!Traffic::FindCloseSpawn(&at, &bearing, vehBase, reach)) return;
		if (air) at.z += kAirLift;

		float heading = Traffic::RoadHeadingAt(at, bearing + kPi);
		Traffic::SpawnOptions opts;
		opts.huntTargetID = GetPlayerVehicle() ? GetPlayerVehicle() : pc->refID;
		opts.leash = 6500.0f;
		opts.bailHull = kBailHull;
		opts.airborne = air;
		opts.welcomeOnly = false;

		UInt32 epoch = s_epoch;
		UInt32 vehID = 0, driverID = 0;
		if (!Traffic::SpawnRide(at, heading, vehBase, driverBase, kQuestTag, 0, false, &vehID, &driverID, &opts))
			return;
		if (epoch != s_epoch || !s_active) {
			//turned off or reset mid-spawn, retire the newborn pair immediately
			if (vehID && RideStateForVehicle(vehID) != kState_None) StopRideByVehicle(vehID, false);
			RideCrews::Leave(vehID, TrafficLeftovers::kRetiree);
			RetireRef(vehID, true, driverID);
			RetireRef(driverID, false, vehID);
			return;
		}
		if (s_slots[freeSlot].vehID) {
			freeSlot = -1;
			for (int i = 0; i < (int)kMaxAiSessions; ++i)
				if (!s_slots[i].vehID) {
					freeSlot = i;
					break;
				}
		}
		if (freeSlot < 0) {
			if (RideStateForVehicle(vehID) != kState_None) StopRideByVehicle(vehID, false);
			RideCrews::Leave(vehID, TrafficLeftovers::kRetiree);
			RetireRef(vehID, true, driverID);
			RetireRef(driverID, false, vehID);
			return;
		}
		Slot& slot = s_slots[freeSlot];
		slot = Slot();
		slot.vehID = vehID;
		slot.driverID = driverID;
		slot.targetID = opts.huntTargetID;
		slot.seed = NextRng();
		slot.retargetTimer = 0.5f + RandUnit() * kRetargetSeconds;
		slot.air = air;
		s_recent[s_recentCursor] = vehFormID;
		s_recentCursor = (s_recentCursor + 1) % kRecentHistory;
		SetRideAggression(vehID, 1.5f);
		SetRideHuntTarget(vehID, opts.huntTargetID);
		if (air) {
			if (Config* profile = ProfileForForm(vehFormID))
				SetRideCruise(vehID, (profile->topSpeed / 70.0f) * kAirCruiseScale);
		}
		Log("insane mode: spawned %08X driver %08X tier %u passengers %u (%u active)",
			vehID, driverID, (UInt32)tier, opts.passengerCount, ActiveCount());
	}

	bool Active() { return s_active; }

	void SetActive(bool on)
	{
		if (on == s_active) return;
		++s_epoch;
		s_active = on;
		if (on) {
			s_rng ^= GetTickCount() * 2654435761u;
			if (!s_rng) s_rng = 0x494E5331;
			s_spawnTimer = 0.25f;
			s_clock = 0;
			for (UInt32& r : s_recent) r = 0;
			s_recentCursor = 0;
			Log("insane mode: enabled");
			return;
		}
		Slot snapshot[kMaxAiSessions];
		UInt32 count = 0;
		for (int i = 0; i < (int)kMaxAiSessions; ++i) {
			if (!s_slots[i].vehID) continue;
			snapshot[count] = s_slots[i];
			RideCrews::Members(snapshot[count].vehID, snapshot[count].crew);
			s_slots[i] = Slot();
			++count;
		}
		for (UInt32 i = 0; i < count; ++i) {
			const Slot& snap = snapshot[i];
			DriveBy::Forget(snap.vehID);
			if (RideStateForVehicle(snap.vehID) != kState_None)
				StopRideByVehicle(snap.vehID, false);
			RideCrews::Leave(snap.vehID, TrafficLeftovers::kRetiree);
			RetireRef(snap.vehID, true, snap.driverID);
			RetireRef(snap.driverID, false, snap.vehID);
			for (UInt32 c = 0; c < RideCrews::kSeats; ++c)
				if (snap.crew[c]) RetireRef(snap.crew[c], false, snap.vehID);
		}
		Log("insane mode: disabled, retired %u rides", count);
	}

	UInt32 ActiveCount()
	{
		UInt32 count = 0;
		for (const Slot& s : s_slots)
			if (s.vehID) ++count;
		return count;
	}

	bool OwnsVehicle(UInt32 vehRefID)
	{
		return s_active && FindSlotByVehicle(vehRefID) >= 0;
	}

	bool OwnsActor(UInt32 actorRefID)
	{
		return s_active && FindSlotByActor(actorRefID) >= 0;
	}

	bool HostilePair(UInt32 actorA, UInt32 actorB)
	{
		if (!s_active || !actorA || !actorB || actorA == actorB) return false;
		int slotA = FindSlotByActor(actorA);
		int slotB = FindSlotByActor(actorB);
		if (slotA < 0 && slotB < 0) return false;
		return slotA != slotB;
	}

	float ErraticSteer(UInt32 vehRefID, float speedMS)
	{
		if (!s_active) return 0;
		int index = FindSlotByVehicle(vehRefID);
		if (index < 0) return 0;
		return InsaneModePolicy::ErraticSteer(s_slots[index].seed, s_clock, speedMS);
	}

	void ApplyOverdrive(UInt32 vehRefID, DrivingDynamics::Parameters& p, bool& boost)
	{
		if (!OwnsVehicle(vehRefID)) return;
		InsaneModePolicy::ApplyOverdrive(p, boost);
	}

	void Update(float dt)
	{
		if (!s_active || s_updating) return;
		if (!std::isfinite(dt) || dt <= 0) return;
		if (dt > 0.1f) dt = 0.1f;
		s_updating = true;

		struct Guard {
			~Guard() { s_updating = false; }
		} guard;

		s_clock += dt;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->parentCell || pc->parentCell->IsInterior()) return;
		if (Racing::Active() || HordeChallenge::Active() || Horde::Active()) return;

		UInt32 epoch = s_epoch;
		float recycleGround2 = kRecycleDistance * kRecycleDistance;
		float recycleAir2 = kAirRecycleDistance * kAirRecycleDistance;

		for (int i = 0; i < (int)kMaxAiSessions; ++i) {
			if (epoch != s_epoch || !s_active) return;
			Slot& slot = s_slots[i];
			if (!slot.vehID) continue;
			RideCrews::Members(slot.vehID, slot.crew);

			TESObjectREFR* veh = ResolveRef(slot.vehID);
			TESObjectREFR* driver = ResolveRef(slot.driverID);
			bool vehLive = AliveVehicle(slot.vehID);
			bool driverLive = AliveActor(driver);
			bool riding = RideStateForVehicle(slot.vehID) != kState_None;
			float limit2 = slot.air ? recycleAir2 : recycleGround2;
			bool farUnseen = veh && Dist2(veh->position, pc->position) > limit2 && !SpawnSafety::InView(veh);

			if (!veh || (!vehLive && !driverLive) || farUnseen || (!riding && !driverLive)) {
				ReleaseSlot(i);
				continue;
			}

			slot.retargetTimer -= dt;
			if (slot.retargetTimer <= 0 || !TargetStillLive(slot.targetID, veh->position)) {
				slot.retargetTimer = kRetargetSeconds * (0.75f + RandUnit() * 0.5f);
				UInt32 nextTarget = PickTarget(i, pc);
				if (nextTarget) {
					slot.targetID = nextTarget;
					if (riding) SetRideHuntTarget(slot.vehID, nextTarget);
				}
			}

			if (!riding && driverLive && !slot.footCombat && slot.targetID) {
				TESObjectREFR* target = ResolveRef(slot.targetID);
				if (target && !target->IsActor()) {
					UInt32 targetDriver = RideDriverForVehicle(target->refID);
					target = targetDriver ? ResolveRef(targetDriver) : pc;
				}
				if (target && target->IsActor() && target != driver) {
					slot.footCombat = true;
					NativeOwnership::StartCombatWith((Actor*)driver, (Actor*)target);
				}
			}
		}

		if (epoch != s_epoch || !s_active) return;
		s_spawnTimer -= dt;
		if (s_spawnTimer <= 0) {
			s_spawnTimer = kSpawnMinGap + RandUnit() * (kSpawnMaxGap - kSpawnMinGap);
			AttemptSpawn(pc);
		}
	}

	void OnWorldReset(bool)
	{
		++s_epoch;
		s_active = false;
		s_clock = 0;
		s_spawnTimer = 0;
		s_driversResolved = false;
		s_drivers.clear();
		for (UInt32& r : s_recent) r = 0;
		s_recentCursor = 0;
		for (Slot& s : s_slots) s = Slot();
	}

	void ForgetRef(UInt32 refID)
	{
		if (!refID) return;
		DriveBy::Forget(refID);
		for (int i = 0; i < (int)kMaxAiSessions; ++i) {
			Slot& s = s_slots[i];
			if (!s.vehID) continue;
			if (s.vehID == refID || s.driverID == refID) {
				s = Slot();
				continue;
			}
			for (UInt32 c = 0; c < RideCrews::kSeats; ++c)
				if (s.crew[c] == refID) s.crew[c] = 0;
			if (s.targetID == refID) s.targetID = 0;
		}
	}
}
