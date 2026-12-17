#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/IdleQueue.h"
#include "nvse/GameUI.h"
#include "internal/havok.h"
#include "drivables/RideMischief.h"
#include "drivables/AiRiderThrow.h"
#include "drivables/Config.h"
#include "drivables/ConfigMenu.h"
#include "drivables/EngineUI.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/HorseAppearance.h"
#include "drivables/HorseCareAccess.h"
#include "drivables/HorseMount.h"
#include "drivables/HorseOwnership.h"
#include "drivables/HorsePetting.h"
#include "drivables/HorseReactions.h"
#include "drivables/HorseTethers.h"
#include "drivables/HorseVoice.h"
#include "drivables/HorseWhistle.h"
#include "drivables/JourneyStops.h"
#include "drivables/Log.h"
#include "drivables/OneBody.h"
#include "drivables/Racing.h"
#include "drivables/ReferenceMoveApi.h"
#include "drivables/RideApi.h"
#include "drivables/RideControls.h"
#include "drivables/RideTransitionAccess.h"
#include "drivables/RobbedRider.h"
#include "drivables/SceneApi.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/SpawnRetirement.h"
#include "drivables/VehicleProfiles.h"
#include "dynamics/RideMischiefPolicy.h"
#include <atomic>
#include <cmath>
#include <Windows.h>

namespace Drivables::RideMischief {
	using namespace RideMischiefPolicy;

	constexpr UInt32 kPushIdle1st = 0x0003C799; //Loose1stPBrahminPush
	constexpr UInt32 kPushIdle3rd = 0x0003C79A; //Loose3rdPBrahminPush
	constexpr UInt32 kXMarker = 0x3B;
	constexpr UInt32 kSetRefPersists = 0x565480;
	constexpr float kMuleKickForce = 9.0f;
	constexpr float kBuckPushForce = 5.0f;
	constexpr float kBoltArrive = 110.0f;
	constexpr float kBoltMarkerCooldown = 15.0f;
	constexpr unsigned kBoltSlots = 8;
	constexpr unsigned kHorseCooldownSlots = 16;
	constexpr UInt32 kActorScanCap = 512;

	struct CachedTarget {
		TargetKind kind = TargetKind::None;
		UInt32 targetID = 0; //vehicle or horse
		UInt32 riderID = 0;
		bool behindHorse = false;
	};

	struct BoltSlot {
		UInt32 horseID = 0;
		UInt32 markerID = 0;
		UInt32 packageID = 0;
		UInt32 world = 0;
		TESPackage* package = nullptr;
		float dest[3] = {};
		float remaining = 0;
		float cooldown = 0;
	};

	struct HorseCooldown {
		UInt32 horseID = 0;
		float remaining = 0;
	};

	struct PendingNoise {
		NiVector3 origin = {};
		UInt32 cellID = 0;
		UInt32 instigatorID = 0;
		float radius = 0;
		bool horn = false;
	};

	constexpr unsigned kNoiseQueueCap = 8;

	static std::atomic<bool> s_targetReady{false};
	static CachedTarget s_target;
	static GrabLatch s_latch;
	static BoltSlot s_bolts[kBoltSlots];
	static HorseCooldown s_horseCooldowns[kHorseCooldownSlots];
	static PendingNoise s_noises[kNoiseQueueCap];
	static unsigned s_noiseCount = 0;
	static float s_actionCooldown = 0;
	static UInt32 s_rng = 0x4D495343;
	static UInt32 s_epoch = 1;
	static bool s_busy = false;

	static UInt32 NextRng()
	{
		s_rng = s_rng * 1664525u + 1013904223u;
		return s_rng;
	}

	static bool GameplayOpen()
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		return ui && ui->currentMode == 1 && !ui->pipBoyMode && !ConsoleIsOpen()
			&& !ConfigMenu::IsOpen() && !MessageMenu::Get();
	}

	static TESObjectREFR* ResolveRef(UInt32 id)
	{
		if (!id) return nullptr;
		TESForm* form = LookupForm(id);
		if (!form || (!form->IsActor() && form->typeID != kFormType_TESObjectREFR)) return nullptr;
		auto* ref = (TESObjectREFR*)form;
		return !ref->IsDeleted() && !ref->GetDisabled() && ref->parentCell ? ref : nullptr;
	}

	static Actor* ResolveLiveActor(UInt32 id)
	{
		TESObjectREFR* ref = ResolveRef(id);
		if (!ref || !ref->IsActor()) return nullptr;
		auto* actor = (Actor*)ref;
		return !actor->GetDead() && actor->baseProcess ? actor : nullptr;
	}

	static Actor* ResolveLiveHorse(UInt32 id)
	{
		Actor* actor = ResolveLiveActor(id);
		return actor && actor->baseForm && HorseAppearance::IsBase(actor->baseForm->refID) ? actor : nullptr;
	}

	static VehicleTraits TraitsFrom(const Config& c)
	{
		VehicleTraits t;
		t.exposedRider = HasExposedRider(c);
		t.hoverBike = c.hoverBike != 0;
		t.livingMount = c.livingMount != 0;
		t.humanPowered = c.humanPowered != 0;
		t.bicycle = c.bicycle != 0;
		t.deckPropulsion = c.deckPropulsion != 0;
		t.motorcycle = c.motorcycle != 0;
		t.boat = c.boat != 0;
		t.fixedWing = c.fixedWing != 0;
		t.tracked = c.tracked != 0;
		t.industrialMachine = c.industrialMachine != 0;
		t.trailer = c.trailer != 0;
		return t;
	}

	static float Dist3(const NiVector3& a, const NiVector3& b)
	{
		float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
		float d2 = dx * dx + dy * dy + dz * dz;
		return std::isfinite(d2) ? std::sqrt(d2) : 1e9f;
	}

	static bool SameSpace(TESObjectCELL* a, TESObjectCELL* b)
	{
		if (!a || !b) return false;
		if (a->IsInterior() || b->IsInterior()) return a == b;
		return a->worldSpace && a->worldSpace == b->worldSpace;
	}

	static bool HorseCoolingDown(UInt32 horseID)
	{
		for (const auto& c : s_horseCooldowns)
			if (c.horseID == horseID && c.remaining > 0) return true;
		return false;
	}

	static void MarkHorseCooldown(UInt32 horseID, float seconds = kHorseSpookCooldown)
	{
		if (!horseID || !(seconds > 0)) return;
		HorseCooldown* slot = &s_horseCooldowns[0];
		for (auto& c : s_horseCooldowns) {
			if (c.horseID == horseID) {
				slot = &c;
				break;
			}
			if (!c.horseID || c.remaining <= 0) {
				slot = &c;
				break;
			}
			if (c.remaining < slot->remaining) slot = &c;
		}
		slot->horseID = horseID;
		slot->remaining = seconds;
	}

	static void PlayPlayerShoveIdle(PlayerCharacter* pc)
	{
		if (!pc || !pc->baseProcess) return;
		bool thirdPerson = pc->IsThirdPerson();
		AnimData* anim = HorseMount::WhistleAnimData(pc, thirdPerson);
		if (!IdleQueue::Available(anim, pc)) return;
		TESForm* idle = LookupForm(thirdPerson ? kPushIdle3rd : kPushIdle1st);
		if (!idle || idle->typeID != kFormType_TESIdleForm)
			idle = LookupForm(kPushIdle3rd);
		if (idle && idle->typeID == kFormType_TESIdleForm)
			anim->PlayIdle((TESIdleForm*)idle);
	}

	static bool EligiblePlayerOnFoot(PlayerCharacter* pc)
	{
		if (!pc || !pc->parentCell || pc->GetDead() || pc->GetHasKnockedState()
			|| pc->GetSitSleepState() || pc->grabbedRef || ActorInWater(pc))
			return false;
		if (GetPlayerVehicle() || HorseCareDriving() || HorseCareMounting()) return false;
		return GameplayOpen();
	}

	static CachedTarget ScanTarget(PlayerCharacter* pc)
	{
		CachedTarget out;
		if (s_actionCooldown > 0 || !EligiblePlayerOnFoot(pc)) return out;
		TESObjectREFR* ref = RideTransitionAccess::CrosshairRef();
		if (!ref || ref == pc || ref->IsDeleted() || ref->GetDisabled() || !ref->parentCell)
			return out;
		if (!SameSpace(pc->parentCell, ref->parentCell)) return out;

		//aiming at a seated rider resolves to their vehicle or horse
		UInt32 targetVeh = 0;
		UInt32 riderID = 0;
		if (ref->IsActor()) {
			if (UInt32 mounted = RideVehicleForDriver(ref->refID)) {
				targetVeh = mounted;
				riderID = ref->refID;
			}
		}

		//horse target (either directly aimed or via its rider)
		Actor* horse = ResolveLiveHorse(targetVeh ? targetVeh : ref->refID);
		if (horse) {
			float dist = Dist3(pc->position, horse->position);
			TargetKind kind = ClassifyHorseDistance(dist);
			if (kind == TargetKind::None) return out;
			if (HorseCareMounting(horse->refID)) return out;
			out.kind = kind;
			out.targetID = horse->refID;
			out.riderID = RideDriverForVehicle(horse->refID);
			out.behindHorse = kind == TargetKind::HorseClose
				&& IsBehindHorse(horse->position.x, horse->position.y, horse->rotation.z,
					pc->position.x, pc->position.y);
			return out;
		}

		//occupied exposed wheelchair/bike/skateboard/unicycle
		UInt32 vehID = targetVeh ? targetVeh : ref->refID;
		if (UInt32 driverID = RideDriverForVehicle(vehID)) {
			TESObjectREFR* veh = ResolveRef(vehID);
			if (!veh) return out;
			float dist = Dist3(pc->position, veh->position);
			if (dist > kCloseReach) return out;
			UInt32 formID = OneBody::ProfileFormForRef(veh);
			Config* profile = formID ? ProfileForForm(formID) : ProfileForVehicle(veh);
			if (!profile || !CanTipOccupied(TraitsFrom(*profile))) return out;
			float vx = 0, vy = 0, heading = 0;
			UInt8 source = 0;
			if (!AiSessionMotion(vehID, vx, vy, heading, source)) return out;
			if (source == kRide_Companion || source == kRide_Race) return out;
			out.kind = TargetKind::OccupiedTip;
			out.targetID = vehID;
			out.riderID = driverID;
			return out;
		}

		//parked light bike/wheelchair/skateboard/unicycle
		if (OneBody::IsHull(ref->refID) && !AnySessionDriving(ref->refID) && !VehicleWrecked(ref->refID)) {
			float dist = Dist3(pc->position, ref->position);
			if (dist > kCloseReach) return out;
			UInt32 formID = OneBody::ProfileFormForRef(ref);
			Config* profile = formID ? ProfileForForm(formID) : nullptr;
			if (!profile || !CanToppleParked(TraitsFrom(*profile))) return out;
			out.kind = TargetKind::ParkedTopple;
			out.targetID = ref->refID;
			return out;
		}

		return out;
	}

	static void ReleaseMarker(UInt32 id)
	{
		TESObjectREFR* marker = JourneyStops::Marker(id);
		if (marker && marker->baseForm && marker->baseForm->refID == kXMarker && (marker->refID >> 24) == 0xFF)
			SafeDeleteSpawnedRef(marker);
	}

	static bool OwnsBoltPackage(const BoltSlot& slot, Actor* horse)
	{
		if (!slot.package || !horse || !horse->baseProcess || horse->baseProcess->processLevel != 0) return false;
		TESPackage* pkg = horse->baseProcess->GetInterruptPackage();
		return pkg == slot.package && pkg->refID == slot.packageID;
	}

	static void EndBolt(unsigned index, const char* why)
	{
		BoltSlot ended = s_bolts[index];
		s_bolts[index] = {};
		s_bolts[index].markerID = ended.markerID;
		s_bolts[index].world = ended.world;
		s_bolts[index].cooldown = kBoltMarkerCooldown;
		if (Actor* horse = ResolveLiveHorse(ended.horseID)) {
			if (OwnsBoltPackage(ended, horse)) horse->baseProcess->StopInterruptPackage();
		}
		Log("mischief bolt: %08X %s", ended.horseID, why);
	}

	static void StartUnmountedHorseBolt(UInt32 horseID, const NiVector3& threat, float strength, const char* why)
	{
		if (!horseID || !(strength > 0)) return;
		UInt32 epoch = s_epoch;
		UInt32 world = SpawnedActorWorld();
		Actor* horse = ResolveLiveHorse(horseID);
		if (!horse || horse->parentCell->IsInterior() || AnySessionDriving(horseID)
			|| HorseCareMounting(horseID) || ActorInWater(horse))
			return;
		Config* profile = ProfileForVehicle(horse);
		if (profile && profile->mountGhoul) return;

		HorseReactions::Frighten(horseID, strength);
		if (epoch != s_epoch || SpawnedActorWorld() != world) return;
		if (HorsePettingRefID() == horseID) StopHorsePetting(false, why);
		if (epoch != s_epoch || SpawnedActorWorld() != world) return;
		horse = ResolveLiveHorse(horseID);
		if (!horse || AnySessionDriving(horseID) || HorseTethers::Contains(horseID)) return;

		//already bolting? refresh timer without spawning a duplicate marker
		unsigned freeSlot = kBoltSlots;
		for (unsigned i = 0; i < kBoltSlots; ++i) {
			if (s_bolts[i].horseID == horseID) {
				s_bolts[i].remaining = kBoltDuration;
				return;
			}
			if (!s_bolts[i].horseID && !s_bolts[i].markerID && freeSlot == kBoltSlots)
				freeSlot = i;
		}
		if (freeSlot == kBoltSlots) return;
		if (!horse->baseProcess || horse->baseProcess->processLevel != 0
			|| horse->baseProcess->GetInterruptPackage())
			return;

		float dx = horse->position.x - threat.x;
		float dy = horse->position.y - threat.y;
		float len = std::hypot(dx, dy);
		if (!std::isfinite(len) || len < 1.0f) {
			dx = std::sin(horse->rotation.z);
			dy = std::cos(horse->rotation.z);
		} else {
			dx /= len;
			dy /= len;
		}
		float dist = kBoltMinDistance + (kBoltMaxDistance - kBoltMinDistance) * ((float)(NextRng() & 0xFFFFu) / 65535.0f);
		NiVector3 dest = {horse->position.x + dx * dist, horse->position.y + dy * dist, horse->position.z};

		TESForm* markerBase = LookupForm(kXMarker);
		if (!markerBase) return;
		auto* created = CdeclCall<TESObjectREFR*>(kAddr_PlaceAtMe, static_cast<TESObjectREFR*>(horse), markerBase, 1u, 0u, 0u, 1.0f);
		if (!created || epoch != s_epoch || SpawnedActorWorld() != world) return;
		UInt32 markerID = created->refID;
		ThisCall(kSetRefPersists, created, true);
		horse = ResolveLiveHorse(horseID);
		TESObjectREFR* marker = JourneyStops::Marker(markerID);
		if (epoch != s_epoch || SpawnedActorWorld() != world || !horse || !marker) {
			if (SpawnedActorWorld() == world) ReleaseMarker(markerID);
			return;
		}
		MoveToRef(marker, horse, dest.x - horse->position.x, dest.y - horse->position.y, 0.0f);
		horse = ResolveLiveHorse(horseID);
		marker = JourneyStops::Marker(markerID);
		if (epoch != s_epoch || SpawnedActorWorld() != world || !horse || !marker
			|| AnySessionDriving(horseID) || !HorseWhistleSameSpace(horse, marker)
			|| !horse->baseProcess || horse->baseProcess->processLevel != 0
			|| horse->baseProcess->GetInterruptPackage()) {
			if (SpawnedActorWorld() == world) ReleaseMarker(markerID);
			return;
		}
		UInt32 flags = kPackageFlag_AlwaysRun | kPackageFlag_AllowFalls;
		BackUpPackage* sent = horse->AddBackUpPackage(marker, nullptr, flags);
		horse = ResolveLiveHorse(horseID);
		TESPackage* pkg = horse && horse->baseProcess && horse->baseProcess->processLevel == 0
			? horse->baseProcess->GetInterruptPackage()
			: nullptr;
		if (epoch != s_epoch || SpawnedActorWorld() != world || !sent || pkg != sent) {
			if (sent && horse && horse->baseProcess && pkg == sent) horse->baseProcess->StopInterruptPackage();
			if (SpawnedActorWorld() == world) ReleaseMarker(markerID);
			return;
		}
		BoltSlot& slot = s_bolts[freeSlot];
		slot = {};
		slot.horseID = horseID;
		slot.markerID = markerID;
		slot.package = pkg;
		slot.packageID = pkg->refID;
		slot.world = world;
		slot.dest[0] = dest.x;
		slot.dest[1] = dest.y;
		slot.dest[2] = dest.z;
		slot.remaining = kBoltDuration;
		Log("mischief bolt: %08X bolted %.0fu (%s %.2f)", horseID, dist, why, strength);
	}

	static void UpdateBolts(float dt)
	{
		UInt32 world = SpawnedActorWorld();
		UInt32 epoch = s_epoch;
		for (unsigned i = 0; i < kBoltSlots; ++i) {
			BoltSlot& slot = s_bolts[i];
			if (!slot.horseID) {
				if (slot.markerID) {
					if (slot.world != world) {
						slot = {};
						continue;
					}
					slot.cooldown -= dt;
					if (slot.cooldown <= 0) {
						UInt32 id = slot.markerID;
						slot = {};
						ReleaseMarker(id);
						if (epoch != s_epoch) return;
					}
				}
				continue;
			}
			if (slot.world != world) {
				slot = {};
				continue;
			}
			Actor* horse = ResolveLiveHorse(slot.horseID);
			if (!horse || AnySessionDriving(slot.horseID) || HorseTethers::Contains(slot.horseID)
				|| !OwnsBoltPackage(slot, horse)) {
				EndBolt(i, "interrupted");
				if (epoch != s_epoch) return;
				continue;
			}
			slot.remaining -= dt;
			float dx = horse->position.x - slot.dest[0];
			float dy = horse->position.y - slot.dest[1];
			if (dx * dx + dy * dy <= kBoltArrive * kBoltArrive || slot.remaining <= 0) {
				EndBolt(i, slot.remaining <= 0 ? "settled" : "arrived");
				if (epoch != s_epoch) return;
			}
		}
	}

	static void ExecuteOccupiedTip(PlayerCharacter* pc, UInt32 vehID, UInt32 riderID)
	{
		UInt32 epoch = s_epoch;
		UInt32 world = SpawnedActorWorld();
		TESObjectREFR* veh = ResolveRef(vehID);
		Actor* rider = ResolveLiveActor(riderID);
		if (!veh || !rider || RideDriverForVehicle(vehID) != riderID) return;

		float vx = 0, vy = 0, heading = 0;
		UInt8 source = 0;
		if (!AiSessionMotion(vehID, vx, vy, heading, source)) return;
		if (source == kRide_Companion || source == kRide_Race) return;

		NiVector3 pcPos = pc->position;
		UInt32 pcRefID = pc->refID;
		float pushX = veh->position.x - pcPos.x;
		float pushY = veh->position.y - pcPos.y;
		float fwdX = std::sin(heading);
		float fwdY = std::cos(heading);
		float tipLinear[3] = {}, tipAngular[3] = {};
		ComputeTipImpulse(pushX, pushY, fwdX, fwdY, vx, vy, kGameUnitsPerHavok, false, tipLinear, tipAngular);

		PlayPlayerShoveIdle(pc);
		if (epoch != s_epoch || SpawnedActorWorld() != world) return;

		//attacked reaction must precede ragdoll because Actor::AttackedBy bails on ragdolling actors
		RobbedRider::Answer(riderID, pcRefID);
		if (epoch != s_epoch || SpawnedActorWorld() != world) return;
		veh = ResolveRef(vehID);
		rider = ResolveLiveActor(riderID);
		if (!veh || !rider || RideDriverForVehicle(vehID) != riderID) return;

		float pLen = std::hypot(pushX, pushY);
		float dirX = pLen > 1e-4f ? pushX / pLen : fwdY;
		float dirY = pLen > 1e-4f ? pushY / pLen : -fwdX;
		float throwVx = vx * 70.0f + dirX * 220.0f;
		float throwVy = vy * 70.0f + dirY * 220.0f;
		AiRiderThrow::Queue(vehID, riderID, pcPos.x, pcPos.y, pcPos.z,
			throwVx, throwVy, "a shove");
		AiRiderThrow::Flush();
		if (epoch != s_epoch || SpawnedActorWorld() != world) return;

		if (OneBody::IsHull(vehID))
			OneBody::SettleAfterRide(vehID, tipLinear, tipAngular);
		Log("mischief tip: shoved %08X off %08X (lin %.2f/%.2f/%.2f ang %.2f/%.2f/%.2f)",
			riderID, vehID, tipLinear[0], tipLinear[1], tipLinear[2],
			tipAngular[0], tipAngular[1], tipAngular[2]);
	}

	static void ExecuteParkedTopple(PlayerCharacter* pc, UInt32 hullID)
	{
		UInt32 epoch = s_epoch;
		UInt32 world = SpawnedActorWorld();
		TESObjectREFR* hull = ResolveRef(hullID);
		if (!hull || !OneBody::IsHull(hullID) || AnySessionDriving(hullID) || VehicleWrecked(hullID))
			return;

		float pushX = hull->position.x - pc->position.x;
		float pushY = hull->position.y - pc->position.y;
		float fwdX = std::sin(hull->rotation.z);
		float fwdY = std::cos(hull->rotation.z);
		float tipLinear[3] = {}, tipAngular[3] = {};
		ComputeTipImpulse(pushX, pushY, fwdX, fwdY, 0, 0, kGameUnitsPerHavok, true, tipLinear, tipAngular);

		PlayPlayerShoveIdle(pc);
		if (epoch != s_epoch || SpawnedActorWorld() != world) return;

		float speed = std::sqrt(tipLinear[0] * tipLinear[0] + tipLinear[1] * tipLinear[1] + tipLinear[2] * tipLinear[2])
			* kGameUnitsPerHavok / 70.0f;
		if (!OneBody::WakeHull(hullID, speed)) return;
		if (epoch != s_epoch || SpawnedActorWorld() != world) return;

		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto* body = (hkpRigidBody*)HkResolveBodyByID(hullID, &wrapper, &root);
		if (body && body->IsMobile() && body->pWorld && !body->pWorld->criticalOperationsLockCount) {
			hkVector4 linear(tipLinear[0], tipLinear[1], tipLinear[2], 0);
			hkVector4 angular(tipAngular[0], tipAngular[1], tipAngular[2], 0);
			body->motion.SetLinearVelocity(&linear);
			body->motion.SetAngularVelocity(&angular);
			body->UpdateMotion();
			Log("mischief topple: pushed parked hull %08X (lin %.2f/%.2f/%.2f ang %.2f/%.2f/%.2f)",
				hullID, tipLinear[0], tipLinear[1], tipLinear[2],
				tipAngular[0], tipAngular[1], tipAngular[2]);
		}
	}

	static void SpookHorseRef(UInt32 horseID, const NiVector3& threat, float strength,
		UInt32 instigatorID, const char* why, bool allowBuck)
	{
		if (!horseID || !(strength > 0) || HorseCoolingDown(horseID)) return;
		UInt32 epoch = s_epoch;
		UInt32 world = SpawnedActorWorld();
		Actor* horse = ResolveLiveHorse(horseID);
		if (!horse || ActorInWater(horse)) return;
		Config* profile = ProfileForVehicle(horse);
		if (profile && profile->mountGhoul) return;

		MarkHorseCooldown(horseID);

		if (AnySessionDriving(horseID)) {
			FrightenHorseByRef(horseID, threat, strength, why);
			if (epoch != s_epoch || SpawnedActorWorld() != world) return;
			UInt32 riderID = RideDriverForVehicle(horseID);
			if (allowBuck && riderID && riderID != (PlayerCharacter::GetSingleton() ? PlayerCharacter::GetSingleton()->refID : 0)) {
				auto traits = HorseOwnership::Experience(horseID);
				float bond = HorseExperiencePolicy::Bond(traits);
				if (ShouldBuckAiRider(NextRng(), strength, traits.nerve, bond)) {
					if (BuckAiHorseRider(horseID, instigatorID, kBuckPushForce)) {
						if (epoch != s_epoch || SpawnedActorWorld() != world) return;
						StartUnmountedHorseBolt(horseID, threat, strength, why);
					}
				}
			}
			return;
		}
		StartUnmountedHorseBolt(horseID, threat, strength, why);
	}

	static void ExecuteHorseSpook(PlayerCharacter* pc, UInt32 horseID, bool closeSlap, bool behind)
	{
		UInt32 epoch = s_epoch;
		UInt32 world = SpawnedActorWorld();
		Actor* horse = ResolveLiveHorse(horseID);
		if (!horse || ActorInWater(horse)) return;
		NiVector3 origin = pc->position;
		UInt32 pcRefID = pc->refID;

		if (closeSlap) {
			PlayPlayerShoveIdle(pc);
			if (epoch != s_epoch || SpawnedActorWorld() != world) return;
			HorseVoice::Foley(horseID, "Data\\Sound\\fx\\drivables\\hap_horse\\reactions\\stroke.wav", 1.0f);
			if (epoch != s_epoch || SpawnedActorWorld() != world) return;

			horse = ResolveLiveHorse(horseID);
			pc = PlayerCharacter::GetSingleton();
			if (!horse || !pc || pc->GetDead()) return;
			bool stillBehind = behind && IsBehindHorse(horse->position.x, horse->position.y, horse->rotation.z, pc->position.x, pc->position.y);
			if (stillBehind && ShouldMuleKick(NextRng(), true) && !pc->GetHasKnockedState()) {
				HorseMount::PlaySoloClip(horse, HorseMount::kSoloAttackBackLegs);
				HorseVoice::Play(horseID, "Data\\Sound\\fx\\drivables\\hap_horse\\rear\\neigh_01.wav",
					0.85f, HorseVoice::Alarm, 1.4f);
				if (epoch != s_epoch || SpawnedActorWorld() != world) return;
				pc = PlayerCharacter::GetSingleton();
				horse = ResolveLiveHorse(horseID);
				if (pc && horse && pc->baseProcess && !pc->GetDead()) {
					NiVector3 from = horse->position;
					pc->baseProcess->PushActorAway(pc, from.x, from.y, from.z,
						pc->AdjustPushForce(kMuleKickForce));
					Log("mischief horse: %08X mule-kicked player from behind", horseID);
				}
			}
			if (epoch != s_epoch || SpawnedActorWorld() != world) return;
			SpookHorseRef(horseID, origin, kRumpSlapStrength, pcRefID, "rump slap", true);
			return;
		}

		//medium-range shout/whistle spook
		PlayOneShotVol("Data\\Sound\\fx\\drivables\\hap_horse\\whistle_rider\\whistle_01.wav", 0.9f, &origin);
		if (epoch != s_epoch || SpawnedActorWorld() != world) return;
		SpookHorseRef(horseID, origin, kShoutStrength, pcRefID, "shout", false);
	}

	static void SpookNearbyUnmountedHorses(const NiVector3& origin, TESObjectCELL* cell,
		float reach, bool horn, UInt32 instigatorID)
	{
		if (!cell || !(reach > 0)) return;
		ProcessManager* pm = ProcessManager::Get();
		if (!pm) return;
		UInt32 horseIDs[16];
		float strengths[16];
		unsigned count = 0;
		UInt32 walked = 0;
		for (auto node = pm->highActors.Head(); node && walked++ < kActorScanCap && count < 16; node = node->next) {
			Actor* actor = node->data;
			if (!actor || !actor->refID || actor->IsDeleted() || actor->GetDisabled() || actor->GetDead())
				continue;
			if (!actor->baseForm || !HorseAppearance::IsBase(actor->baseForm->refID)) continue;
			if (!SameSpace(cell, actor->parentCell)) continue;
			if (!horn && AnySessionDriving(actor->refID)) continue; //gunfire already frightened ridden horses
			float dist = Dist3(origin, actor->position);
			float strength = horn ? HornSpookStrength(dist, reach) : GunshotSpookStrength(dist, reach);
			if (strength <= 0) continue;
			horseIDs[count] = actor->refID;
			strengths[count] = strength;
			++count;
		}
		UInt32 epoch = s_epoch;
		UInt32 world = SpawnedActorWorld();
		for (unsigned i = 0; i < count; ++i) {
			if (epoch != s_epoch || SpawnedActorWorld() != world) return;
			SpookHorseRef(horseIDs[i], origin, strengths[i], instigatorID, horn ? "horn" : "gunfire", horn);
		}
	}

	void FilterInput(OSInputGlobals* input)
	{
		if (!input) return;
		bool rawDown = RideControls::GrabRawDown(input);
		bool ready = s_targetReady.load(std::memory_order_acquire);
		if (s_latch.Step(rawDown, ready)) {
			RideControls::SuppressGrabRaw(input);
			SuppressMappedControl(input, eCtrlID_Grab);
		}
	}

	static CachedTarget ValidateCached(PlayerCharacter* pc, const CachedTarget& cached)
	{
		if (cached.kind == TargetKind::None || !cached.targetID || !EligiblePlayerOnFoot(pc)) return {};
		TESObjectREFR* ref = ResolveRef(cached.targetID);
		if (!ref || !SameSpace(pc->parentCell, ref->parentCell)) return {};
		float dist = Dist3(pc->position, ref->position);
		if (cached.kind == TargetKind::OccupiedTip) {
			if (dist > kCloseReach + 65.0f || RideDriverForVehicle(cached.targetID) != cached.riderID) return {};
			return cached;
		}
		if (cached.kind == TargetKind::ParkedTopple) {
			if (dist > kCloseReach + 40.0f || !OneBody::IsHull(cached.targetID)
				|| AnySessionDriving(cached.targetID) || VehicleWrecked(cached.targetID)) return {};
			return cached;
		}
		Actor* horse = ResolveLiveHorse(cached.targetID);
		if (!horse || HorseCareMounting(horse->refID)) return {};
		float maxDist = cached.kind == TargetKind::HorseClose ? kCloseReach + 65.0f : kShoutMaxReach + 80.0f;
		if (dist > maxDist) return {};
		CachedTarget out = cached;
		out.riderID = RideDriverForVehicle(horse->refID);
		out.behindHorse = cached.kind == TargetKind::HorseClose
			&& IsBehindHorse(horse->position.x, horse->position.y, horse->rotation.z,
				pc->position.x, pc->position.y);
		return out;
	}

	static void DrainNoises()
	{
		unsigned count = s_noiseCount;
		if (!count) return;
		PendingNoise batch[kNoiseQueueCap];
		for (unsigned i = 0; i < count; ++i) batch[i] = s_noises[i];
		s_noiseCount = 0;
		UInt32 epoch = s_epoch;
		UInt32 world = SpawnedActorWorld();
		for (unsigned i = 0; i < count; ++i) {
			if (epoch != s_epoch || SpawnedActorWorld() != world) return;
			TESForm* form = batch[i].cellID ? LookupForm(batch[i].cellID) : nullptr;
			TESObjectCELL* cell = form && form->typeID == kFormType_TESObjectCELL ? (TESObjectCELL*)form : nullptr;
			if (!cell) continue;
			SpookNearbyUnmountedHorses(batch[i].origin, cell, batch[i].radius,
				batch[i].horn, batch[i].instigatorID);
		}
	}

	void Update(float dt)
	{
		if (s_busy) return;
		s_busy = true;

		struct Guard {
			~Guard() { s_busy = false; }
		} guard;

		if (std::isfinite(dt) && dt > 0) {
			if (dt > 0.1f) dt = 0.1f;
			if (s_actionCooldown > 0) s_actionCooldown = (s_actionCooldown > dt) ? s_actionCooldown - dt : 0;
			for (auto& c : s_horseCooldowns) {
				if (c.remaining > 0) {
					c.remaining -= dt;
					if (c.remaining <= 0) c = {};
				}
			}
			UpdateBolts(dt);
		}

		DrainNoises();

		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (s_latch.TakePending()) {
			CachedTarget action = ScanTarget(pc);
			if (action.kind == TargetKind::None) action = ValidateCached(pc, s_target);
			if (action.kind != TargetKind::None && pc) {
				s_actionCooldown = kActionCooldown;
				if (action.kind == TargetKind::OccupiedTip)
					ExecuteOccupiedTip(pc, action.targetID, action.riderID);
				else if (action.kind == TargetKind::ParkedTopple)
					ExecuteParkedTopple(pc, action.targetID);
				else if (action.kind == TargetKind::HorseClose || action.kind == TargetKind::HorseShout)
					ExecuteHorseSpook(pc, action.targetID, action.kind == TargetKind::HorseClose, action.behindHorse);
			}
		}

		pc = PlayerCharacter::GetSingleton();
		s_target = ScanTarget(pc);
		s_targetReady.store(s_target.kind != TargetKind::None, std::memory_order_release);
	}

	void OnHornBlast(const NiVector3& origin, TESObjectCELL* cell, float radius)
	{
		if (!cell || !cell->refID || s_noiseCount >= kNoiseQueueCap) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		s_noises[s_noiseCount++] = {origin, cell->refID, pc ? pc->refID : 0, radius, true};
	}

	void OnGunshot(const NiVector3& origin, TESObjectCELL* cell, float radius)
	{
		if (!cell || !cell->refID || s_noiseCount >= kNoiseQueueCap) return;
		s_noises[s_noiseCount++] = {origin, cell->refID, 0, radius, false};
	}

	void OnWorldReset()
	{
		++s_epoch;
		s_rng ^= GetTickCount() * 2654435761u;
		if (!s_rng) s_rng = 0x4D495343;
		s_targetReady.store(false, std::memory_order_release);
		s_target = {};
		s_latch.Reset();
		s_noiseCount = 0;
		s_actionCooldown = 0;
		for (auto& c : s_horseCooldowns) c = {};
		for (auto& b : s_bolts) b = {};
	}
}
