#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/nvse/SafeWrite.h"
#include "SealedCab.h"
#include "SealedCabPolicy.h"
#include "HullShots.h"
#include "SceneApi.h"
#include "BonnetDamage.h"
#include "DoorDamageRuntime.h"
#include "GlassDamageRuntime.h"
#include "VehicleAddonParts.h"
#include "VehicleGlass.h"
#include "SeatOccupancy.h"
#include "Config.h"
#include "SessionLimits.h"
#include "RideApi.h"
#include "VehicleCombat.h"
#include "Log.h"
#include <Windows.h>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace Drivables::SealedCab {
	static_assert(Registry::kSlots >= kMaxAiSessions);

	constexpr UInt32 kIsGhost = 0x8ACE90;
	//sub_8ff350 target ghost test, the observer test at 0x8ff7b8 stays native
	constexpr UInt32 kDetectionSite = 0x8FF7C7;
	//sub_899200 melee swing drops a ghosted target before it calls combathit
	constexpr UInt32 kMeleeTargetSite = 0x899822;
	//actor::combathit ghost test on its target, before any hit data exists
	constexpr UInt32 kCombatGateSite = 0x899CE8;
	//actor::combathit vtable +0x3d8 call (0x8c2190) before hitme: creature venom, weapon/projectile effects and poison
	constexpr UInt32 kHitMagicSite = 0x899E25;
	//actor::hitme(hitdata*, char), every damage route's sink, ret 8
	constexpr UInt32 kHitMe = 0x89A760;
	constexpr UInt32 kSetCachedHeight = 0x885360;
	//actor::isinvulnerable's two ghost tests and actor::attackedby's victim test, opened for one admitted shot
	constexpr UInt32 kInvulnerableSites[2] = {0x8BD75F, 0x8BD76F};
	constexpr UInt32 kAttackedBySite = 0x898818;

	//offsets match the engine's builder 0x9b5170
	struct HitData {
		TESObjectREFR* source;
		Actor* target;
		void* projectile;
		UInt32 weaponAV;
		SInt32 location;
		float healthDamage;
		float weaponBaseDamage;
		float fatigueDamage;
		float limbDamage;
		UInt8 pad24[0x34];
		UInt32 flags;
	};

	static_assert(offsetof(HitData, healthDamage) == 0x14 && offsetof(HitData, limbDamage) == 0x20
		&& offsetof(HitData, flags) == 0x58);
	//0x9b6620 moves a partless hit's health damage into limb damage under location 14
	constexpr SInt32 kLocationNone = 14;
	constexpr UInt32 kHitExplosion = 0x2000;

	static Registry s_registry;
	//passengers parked above their ride: hits route like the driver's, the engine never detects them, it would aim at the capsule
	static Registry s_crew;
	//occupants left unghosted so the engine fights them in their seats
	static Registry s_targets;
	static std::atomic<bool> s_detected[Registry::kSlots];
	static bool s_detectedLogged[Registry::kSlots];
	static DWORD s_mainThread = 0;
	static bool s_installed = false;
	static UInt32 s_routed = 0;
	static std::atomic<UInt32> s_swings{0}, s_gateMelee{0}, s_gateProjectile{0};
	static UInt32 s_gateLogged = 0;
	static Admissions s_admissions;
	static bool s_glassInstalled = false;
	//main thread only, the driver and projectile of the one hit resolving through an opening
	static UInt32 s_admittedDriver = 0;
	static void* s_admittedProjectile = nullptr;
	static UInt32 s_gapLogs = 0, s_openingLogs = 0, s_unsealedLogs = 0;
	//a shape sits a handful of nodes under its vehicle root
	constexpr UInt32 kShownDepth = 16;
	//vatscameradata: queued actions tList at +0, camera mode at +8, 4 is playback
	constexpr UInt32 kVatsCameraData = 0x11F2250, kVatsModeOffset = 8, kVatsPlayback = 4;
	//0x899fa4 keeps the action's damage, computed when the shot was queued, while this byte is set
	constexpr UInt32 kActionKeepsDamage = 4;
	//main thread only, the playing action whose queued damage one admitted hit set aside
	static UInt8* s_freshAction = nullptr;
	static UInt8 s_freshKeep = 0;

	static bool IsGhost(Actor* actor) { return ThisCall<bool>(kIsGhost, actor); }

	static UInt32 SealedVehicle(UInt32 occupantID)
	{
		if (UInt32 vehicle = s_registry.VehicleFor(occupantID)) return vehicle;
		if (UInt32 vehicle = s_crew.VehicleFor(occupantID)) return vehicle;
		return s_targets.VehicleFor(occupantID);
	}

	static bool __fastcall TargetGhost(Actor* target)
	{
		if (!IsGhost(target)) return false;
		unsigned slot = s_registry.Slot(target->refID);
		if (slot >= Registry::kSlots) return true;
		s_detected[slot].store(true, std::memory_order_relaxed);
		return false;
	}

	static bool __fastcall MeleeTargetGhost(Actor* target)
	{
		if (!IsGhost(target)) return false;
		if (!SealedVehicle(target->refID)) return true;
		s_swings.fetch_add(1, std::memory_order_relaxed);
		return false;
	}

	static bool MainThread() { return GetCurrentThreadId() == s_mainThread; }

	static bool __fastcall AdmittedGhost(Actor* actor)
	{
		if (!IsGhost(actor)) return false;
		return !(MainThread() && s_admittedDriver && actor->refID == s_admittedDriver);
	}

	//only while the action still heads the queue, a finished one may already be freed
	static void RestoreQueuedDamage()
	{
		if (!s_freshAction) return;
		if (*(UInt8**)kVatsCameraData == s_freshAction) s_freshAction[kActionKeepsDamage] = s_freshKeep;
		s_freshAction = nullptr;
	}

	//vats worked the queued damage out against the ghosted driver behind the hull, a shot through an opening takes the hit's own
	static void UseFreshDamage()
	{
		RestoreQueuedDamage();
		auto* vats = (UInt8*)kVatsCameraData;
		if (*(const UInt32*)(vats + kVatsModeOffset) != kVatsPlayback) return;
		UInt8* action = *(UInt8**)vats;
		if (!action || !action[kActionKeepsDamage]) return;
		s_freshAction = action;
		s_freshKeep = action[kActionKeepsDamage];
		action[kActionKeepsDamage] = 0;
	}

	//the projectile carries an admission toward this very driver
	static bool AdmitShot(Actor* target, Projectile* projectile)
	{
		if (!s_glassInstalled || !MainThread()) return false;
		Admission* entry = s_admissions.Find((std::uintptr_t)projectile, projectile->refID, GetTickCount64());
		if (!entry || !entry->glass || entry->driver != target->refID) return false;
		s_admittedDriver = target->refID;
		s_admittedProjectile = projectile;
		return true;
	}

	static bool __fastcall CombatGhost(Actor* target, void* projectile)
	{
		if (MainThread()) RestoreQueuedDamage();
		if (!IsGhost(target)) return false;
		bool sealed = SealedVehicle(target->refID) != 0;
		if (sealed && projectile && AdmitShot(target, (Projectile*)projectile)) {
			UseFreshDamage();
			return false;
		}
		if (sealed) (projectile ? s_gateProjectile : s_gateMelee).fetch_add(1, std::memory_order_relaxed);
		return !OpensCombatGate(sealed, projectile != nullptr);
	}

	//combathit's third argument is the projectile, null for melee
	__declspec(naked) static void CombatGhostThunk()
	{
		__asm {
			mov edx, [ebp+10h]
			jmp CombatGhost
		}
	}

	//the six prologue bytes the entry jump displaced
	__declspec(naked) static void HitMeOriginal()
	{
		__asm {
			push ebx
			mov ebx, esp
			sub esp, 8
			mov eax, 0x89A766
			jmp eax
		}
	}

	using HitMeFn = void(__thiscall*)(Actor*, HitData*, char);

	//main thread only: the occupant of an open seat, its ride, the share of rounds its hull takes and what is owed
	static UInt32 s_coverOccupant = 0, s_coverVehicle = 0;
	static float s_coverShare = 0, s_coverOwed = 0;

	void Cover(UInt32 occupantID, UInt32 vehicleID, float share)
	{
		if (!(share > 0) || !occupantID || !vehicleID) occupantID = vehicleID = 0;
		if (occupantID != s_coverOccupant || vehicleID != s_coverVehicle) s_coverOwed = 0;
		s_coverOccupant = occupantID;
		s_coverVehicle = vehicleID;
		s_coverShare = occupantID ? share : 0;
	}

	//every round adds what the hull does not take of it, a whole round owed reaches the occupant
	static bool CoverTakes(Actor* target, const HitData* data)
	{
		if (!s_coverOccupant || target->refID != s_coverOccupant || !data->projectile || (data->flags & kHitExplosion)) return false;
		s_coverOwed += 1.0f - s_coverShare;
		if (s_coverOwed < 1.0f) return true;
		s_coverOwed -= 1.0f;
		return false;
	}

	static bool AttackerIsCreature(Actor* attacker)
	{
		return attacker && attacker->baseForm && attacker->baseForm->typeID == kFormType_TESCreature;
	}

	static void __fastcall HitMeHook(Actor* target, void*, HitData* data, char flag)
	{
		UInt32 vehicleID = target && data ? SealedVehicle(target->refID) : 0;
		const bool ghost = vehicleID && IsGhost(target);
		//a stale or recycled id never shields an actor the ride no longer ghosts
		if (vehicleID && !ghost && !s_targets.VehicleFor(target->refID)) vehicleID = 0;
		bool mainThread = MainThread();
		//an unghosted occupant never crosses the combathit ghost gate, its opening shot is admitted here
		if (vehicleID && !ghost && mainThread && data->projectile && !AdmitShot(target, (Projectile*)data->projectile)) {
			s_admittedDriver = 0;
			s_admittedProjectile = nullptr;
		}
		bool admitted = vehicleID && mainThread && s_admittedDriver == target->refID
			&& data->projectile && data->projectile == s_admittedProjectile;
		HitRoute route = RouteHit(vehicleID != 0, mainThread, data && (data->flags & kHitExplosion), admitted);
		if (!vehicleID && mainThread && target && data && CoverTakes(target, data)) {
			vehicleID = s_coverVehicle;
			route = HitRoute::Hull;
		}
		if (route == HitRoute::Native) {
			if (!admitted) {
				reinterpret_cast<HitMeFn>(&HitMeOriginal)(target, data, flag);
				return;
			}
			Projectile* projectile = (Projectile*)s_admittedProjectile;
			const UInt32 targetID = target->refID;
			const float damage = data->healthDamage;
			s_admissions.Spend(s_admissions.Find((std::uintptr_t)projectile, projectile->refID, GetTickCount64()));
			reinterpret_cast<HitMeFn>(&HitMeOriginal)(target, data, flag);
			RestoreQueuedDamage();
			s_admittedDriver = 0;
			s_admittedProjectile = nullptr;
			Log("sealed cab: shot through an opening hit occupant %08X of %08X for %.1f", targetID, vehicleID, damage);
			return;
		}
		const float health = data->healthDamage, limb = data->limbDamage, fatigue = data->fatigueDamage;
		const SInt32 location = data->location;
		float raw = health > 0 ? health : location == kLocationNone && limb > 0 ? limb
																				: 0;
		data->healthDamage = 0;
		data->limbDamage = 0;
		float dealt = 0;
		const char* source = "hit";
		Actor* attacker = data->source && data->source->IsActor() ? (Actor*)data->source : nullptr;
		if (route == HitRoute::Hull) {
			TESForm* form = LookupForm(vehicleID);
			TESObjectREFR* vehicle = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
			if (raw > 0) dealt = CombatHullHitDamage(vehicle, attacker, raw);
			else if (AttackerIsCreature(attacker)) {
				//the hit builder's own creature source, actor vtable +0x444
				raw = (float)ThisCall<SInt32>(*(UInt32*)(*(UInt32*)attacker + 0x444), attacker);
				source = "creature";
				dealt = CombatHullHitDamage(vehicle, attacker, raw);
			} else if (attacker) {
				source = "weapon";
				dealt = CombatHullMeleeDamage(vehicle, attacker, &raw);
			}
		}
		if (++s_routed <= 40 || s_routed % 25 == 0)
			Log("sealed cab: hit %u on occupant %08X from %08X %s, location %d health %.1f limb %.1f fatigue %.1f, %s %.1f, hull %08X took %.1f",
				s_routed, target->refID, attacker ? attacker->refID : 0,
				route == HitRoute::Drop ? "dropped" : data->projectile ? "projectile"
																	   : "melee",
				location, health, limb, fatigue, source, raw, vehicleID, dealt);
	}

	//explosion::applydamage 0x9b00a0 after hitme: knockdown 0x9b0d70 and the object effect getter 0x726070
	constexpr UInt32 kBlastKnockdownSite = 0x9B0840, kBlastEffectSite = 0x9B0613;
	static CallDetour s_blastKnockdown, s_blastEffect;
	static std::atomic<UInt32> s_blastsShielded{0}, s_magicShielded{0};

	static bool __fastcall HitMagic(Actor* attacker, void*, void* weapon, Actor* target, Projectile* projectile, UInt8* out)
	{
		UInt32 vehicleID = target ? SealedVehicle(target->refID) : 0;
		if (vehicleID && !IsGhost(target) && !s_targets.VehicleFor(target->refID)) vehicleID = 0;
		bool mainThread = MainThread();
		bool admitted = vehicleID && mainThread && projectile && AdmitShot(target, projectile);
		if (ShieldsHitMagic(vehicleID != 0, mainThread, admitted)) {
			if (out) *out = 0;
			s_magicShielded.fetch_add(1, std::memory_order_relaxed);
			return false;
		}
		UInt32 fn = *(const UInt32*)(*(const UInt32*)attacker + 0x3D8);
		return ThisCall<bool>(fn, attacker, weapon, target, projectile, out);
	}

	static void __fastcall BlastKnockdown(void* explosion, void*, Actor* target, float force)
	{
		if (target && SealedVehicle(target->refID)) {
			s_blastsShielded.fetch_add(1, std::memory_order_relaxed);
			return;
		}
		ThisCall<void>(s_blastKnockdown.GetOverwrittenAddr(), explosion, target, force);
	}

	static void* __fastcall BlastEffect(void* effects, Actor* target)
	{
		if (target && SealedVehicle(target->refID)) return nullptr;
		return ThisCall<void*>(s_blastEffect.GetOverwrittenAddr(), effects);
	}

	//the blast's target sits in applydamage's frame at ebp-28h
	__declspec(naked) static void BlastEffectThunk()
	{
		__asm {
			mov edx, [ebp-28h]
			jmp BlastEffect
		}
	}

	static void ApplyReach(Actor* driver, TESObjectREFR* vehicle)
	{
		auto* cache = driver->baseProcess ? driver->baseProcess->cachedValues : nullptr;
		if (!cache) return;
		float radius = HullCombatRadius(vehicle, true);
		if (!std::isfinite(radius) || radius <= 0) return;
		if ((cache->flags & BaseProcess::CachedValues::kCached_Height) && cache->height == radius) return;
		//0x9a64d0 subtracts both actors' cached heights before the reach test
		ThisCall<void>(kSetCachedHeight, driver->baseProcess, radius);
	}

	//clearing the valid bit hands the height back to the engine's own computation
	static void ReleaseReach(Actor* driver)
	{
		if (driver && driver->baseProcess && driver->baseProcess->cachedValues)
			driver->baseProcess->cachedValues->flags &= ~BaseProcess::CachedValues::kCached_Height;
	}

	//a later plugin rewriting the hitme entry would leave the melee gate open with no sink behind it
	static bool SinkIntact()
	{
		return *(UInt8*)kHitMe == 0xE9 && kHitMe + 5 + *(SInt32*)(kHitMe + 1) == (UInt32)HitMeHook;
	}

	bool Seal(Actor* driver, TESObjectREFR* vehicle)
	{
		if (!s_installed || !driver || !vehicle) return false;
		if (!SinkIntact()) {
			s_installed = false;
			s_registry.Reset();
			Log("sealed cab: hitme entry rewritten by another plugin, closed cabs stay as before");
			return false;
		}
		bool fresh = s_registry.VehicleFor(driver->refID) != vehicle->refID;
		if (!s_registry.Seal(driver->refID, vehicle->refID)) {
			if (fresh) Log("sealed cab: driver %08X refused, registry full", driver->refID);
			return false;
		}
		unsigned slot = s_registry.Slot(driver->refID);
		if (slot >= Registry::kSlots) return false;
		if (fresh) {
			s_detected[slot].store(false, std::memory_order_relaxed);
			s_detectedLogged[slot] = false;
			Log("sealed cab: driver %08X sealed in %08X", driver->refID, vehicle->refID);
		}
		ApplyReach(driver, vehicle);
		//a window left by a combathit that never reached hitme closes by the next frame
		s_admittedDriver = 0;
		s_admittedProjectile = nullptr;
		if (!s_detectedLogged[slot] && s_detected[slot].load(std::memory_order_relaxed)) {
			s_detectedLogged[slot] = true;
			Log("sealed cab: driver %08X detected", driver->refID);
		}
		UInt32 swings = s_swings.load(std::memory_order_relaxed);
		UInt32 melee = s_gateMelee.load(std::memory_order_relaxed);
		UInt32 shots = s_gateProjectile.load(std::memory_order_relaxed);
		UInt32 total = swings + melee + shots;
		if (total != s_gateLogged && (s_gateLogged < 40 || total % 25 == 0)) {
			s_gateLogged = total;
			Log("sealed cab: swings %u at sealed drivers, combathit melee %u passed, projectile %u blocked",
				swings, melee, shots);
		}
		return true;
	}

	void Unseal(UInt32 driverID, Actor* driver, const char* reason)
	{
		if (!s_registry.VehicleFor(driverID)) return;
		s_registry.Unseal(driverID);
		if (driver && driver->refID == driverID) ReleaseReach(driver);
		Log("sealed cab: driver %08X unsealed (%s)", driverID, reason);
	}

	static float NearestPick(NiAVObject* root, const NiVector3& origin, const NiVector3& direction,
		bool visibleOnly, const char** name)
	{
		if (name) *name = nullptr;
		NiPick pick(root);
		pick.pickType = NiPick::PICK_ALL;
		pick.sortType = NiPick::SORT_NO;
		pick.intersectType = NiPick::INTERSECT_TRIANGLE;
		pick.coordType = NiPick::COORDS_WORLD;
		pick.bFrontOnly = false;
		pick.observeCull = visibleOnly;
		float nearest = INFINITY;
		if (!pick.Pick(origin, direction)) return nearest;
		for (UInt32 i = 0; i < pick.numResults && i < pick.results.Size(); i++) {
			NiPick::Result* hit = pick.results[i];
			if (!hit || !hit->result || !std::isfinite(hit->distance) || hit->distance < 0) continue;
			const char* shape = hit->result->GetName();
			//light beams are triangles that stop nothing
			if (shape && (!strcmp(shape, "HeadlightConeL") || !strcmp(shape, "HeadlightConeR"))) continue;
			if (hit->distance < nearest) {
				nearest = hit->distance;
				if (name) *name = shape;
			}
		}
		return nearest;
	}

	//0xe9c490 drops a hidden object and with it its branch when the pick observes the cull flag
	static bool Shown(const NiAVObject* object, const NiAVObject* root)
	{
		for (UInt32 depth = 0; object && depth < kShownDepth; depth++) {
			if (object->m_flags & 1) return false;
			if (object == root) return true;
			object = object->m_parent;
		}
		return true;
	}

	struct Opening {
		float pane = INFINITY, solid = INFINITY;
		const char* solidName = nullptr;
	};

	//one pick over every triangle from a distance on: the nearest lost pane and the nearest thing the car shows
	static Opening Survey(NiAVObject* root, const NiVector3& origin, const NiVector3& direction, float from,
		NiAVObject* const* panes, UInt32 paneCount)
	{
		Opening seen;
		NiPick pick(root);
		pick.pickType = NiPick::PICK_ALL;
		pick.sortType = NiPick::SORT_NO;
		pick.intersectType = NiPick::INTERSECT_TRIANGLE;
		pick.coordType = NiPick::COORDS_WORLD;
		pick.bFrontOnly = false;
		pick.observeCull = false;
		if (!pick.Pick(origin, direction)) return seen;
		for (UInt32 i = 0; i < pick.numResults && i < pick.results.Size(); i++) {
			NiPick::Result* hit = pick.results[i];
			if (!hit || !hit->result || !std::isfinite(hit->distance) || hit->distance < from) continue;
			bool pane = false;
			for (UInt32 p = 0; p < paneCount && !pane; p++) pane = hit->result == panes[p];
			if (pane) {
				if (hit->distance < seen.pane) seen.pane = hit->distance;
				continue;
			}
			const char* shape = hit->result->GetName();
			if (shape && (!strcmp(shape, "HeadlightConeL") || !strcmp(shape, "HeadlightConeR"))) continue;
			if (hit->distance < seen.solid && Shown(hit->result, root)) {
				seen.solid = hit->distance;
				seen.solidName = shape;
			}
		}
		return seen;
	}

	//the driver or seated occupant whose bones the ray meets first past the contact
	static Actor* NearestOccupant(UInt32 vehicleID, const HullShots::RayHits& hits, float fraction, float& bone, UInt32& seatOut)
	{
		Actor* nearest = nullptr;
		bone = INFINITY;
		seatOut = 0;
		for (UInt32 seat = 0; seat <= kPassengerCapacity; seat++) {
			const UInt32 id = seat ? SeatOccupancy::At(vehicleID, seat) : VehicleDriver(vehicleID);
			TESForm* form = id ? LookupForm(id) : nullptr;
			if (!form || !form->IsActor()) continue;
			const float distance = HullShots::BoneHitDistance(hits, id, fraction);
			if (distance < bone) {
				bone = distance;
				nearest = (Actor*)form;
				seatOut = seat;
			}
		}
		return nearest;
	}

	//nobody on the ray: a round that came in by a lost pane flies on until the car shows it something
	static bool ThroughOpening(Projectile* projectile, TESObjectREFR* hull, const NiVector3& origin,
		const NiVector3& contact, const HullShots::RayHits& hits, float fraction)
	{
		NiAVObject* panes[VehicleGlass::kPanelCapacity];
		const UInt32 paneCount = ShatteredGlassPanes(hull, panes, VehicleGlass::kPanelCapacity);
		auto* root = paneCount ? (NiAVObject*)GetVehicleNode(hull) : nullptr;
		if (!root) return false;
		const float distance = fraction * hits.length;
		NiVector3 ray((contact.x - origin.x) / distance, (contact.y - origin.y) / distance,
			(contact.z - origin.z) / distance);
		float first = HullShots::ContactDistance(hits, hull->refID, -1.0f, 0);
		if (!(first < distance)) first = distance;
		const Opening seen = Survey(root, origin, ray, first - BonnetDamage::kShellReach, panes, paneCount);
		const float later = seen.solid < INFINITY
			? HullShots::ContactDistance(hits, hull->refID, fraction, seen.solid)
			: INFINITY;
		const bool passes = EntersOpening(first, seen.pane) && OpeningPasses(distance, seen.solid, later);
		if (++s_openingLogs <= 40 || s_openingLogs % 25 == 0)
			Log("sealed cab: shot %08X at %08X contact %.1f of first %.1f, lost pane %.1f, car solid %.1f (%s), later contact %.1f, %s",
				projectile->refID, hull->refID, distance, first, seen.pane, seen.solid,
				seen.solidName ? seen.solidName : "none", later, passes ? "passes" : "stopped");
		return passes;
	}

	void ShotContact(Projectile* projectile, TESObjectREFR* ref, const NiVector3& contact)
	{
		if (!s_installed || !projectile || !MainThread()) return;
		Admission* entry = s_admissions.Find((std::uintptr_t)projectile, projectile->refID, GetTickCount64());
		//an opening shot lives past an impact only on a sealed occupant, whose hit still has the ghost gate to cross
		if (entry && entry->glass && (!ref || ref->refID != entry->driver || !SealedVehicle(entry->driver)))
			entry->glass = false;
	}

	bool RayContact(Projectile* projectile, TESObjectREFR* hull, const NiVector3& origin, const NiVector3& contact,
		const HullShots::RayHits& hits, float fraction, UInt32* occupantOut)
	{
		if (!s_installed || !projectile || !hull || !MainThread() || !(hits.length > 0)) return true;
		const UInt64 now = GetTickCount64();
		if (Admission* entry = s_admissions.Find((std::uintptr_t)projectile, projectile->refID, now)) {
			const bool passes = entry->glass && entry->vehicle == hull->refID
				&& PassesContact(entry->Distance(&contact.x), entry->driverDistance);
			if (passes && occupantOut) *occupantOut = entry->driver;
			return !passes;
		}
		if (!(fraction > 0)) return true;
		float bone = INFINITY;
		UInt32 seat = 0;
		Actor* occupant = NearestOccupant(hull->refID, hits, fraction, bone, seat);
		//a caller after an occupant to redirect to has no use for an empty opening
		if (!occupant) return occupantOut || !ThroughOpening(projectile, hull, origin, contact, hits, fraction);
		//a ghost the cab has not sealed is the hull to every round that would reach its body
		if (IsGhost(occupant) && (!s_glassInstalled || !SealedVehicle(occupant->refID))) {
			if (++s_unsealedLogs <= 20 || s_unsealedLogs % 50 == 0)
				Log("sealed cab: shot %08X at %08X meets seat %u %08X's bones at %.1f, a ghost the cab has not sealed, the hull takes it",
					projectile->refID, hull->refID, seat, occupant->refID, bone);
			return true;
		}
		Admission shot;
		for (unsigned a = 0; a < 3; a++) {
			shot.origin[a] = (&origin.x)[a];
			shot.direction[a] = ((&contact.x)[a] - (&origin.x)[a]) / (fraction * hits.length);
		}
		auto* root = (NiAVObject*)GetVehicleNode(hull);
		if (!root) return true;
		NiVector3 ray(shot.direction[0], shot.direction[1], shot.direction[2]);
		const char* solidName = nullptr;
		const float solid = NearestPick(root, origin, ray, true, &solidName);
		bool open = CabOpen(solid, bone);
		if (++s_gapLogs <= 40 || s_gapLogs % 25 == 0)
			Log("sealed cab: shot %08X at %08X meets seat %u %08X's bones at %.1f, car solid %.1f (%s), %s",
				projectile->refID, hull->refID, seat, occupant->refID, bone, solid, solidName ? solidName : "none",
				open ? "admitted through an opening" : "refused, the car stands before it");
		if (!open) return true;
		shot.projectile = (std::uintptr_t)projectile;
		shot.projectileID = projectile->refID;
		shot.vehicle = hull->refID;
		shot.driver = occupant->refID;
		shot.driverDistance = bone;
		shot.expires = now + kAdmissionLifeMs;
		shot.glass = true;
		const bool admitted = s_admissions.Add(shot, now);
		if (admitted && occupantOut) *occupantOut = occupant->refID;
		return !admitted;
	}

	bool IsSealedVehicle(UInt32 vehicleID)
	{
		return s_registry.DriverFor(vehicleID) != 0;
	}

	bool IsSealed(UInt32 occupantID)
	{
		return SealedVehicle(occupantID) != 0;
	}

	bool SealOccupant(Actor* occupant, TESObjectREFR* vehicle, UInt32 seat)
	{
		if (!s_installed || !occupant || !vehicle || !SinkIntact()) return false;
		bool fresh = s_crew.VehicleFor(occupant->refID) != vehicle->refID;
		if (!s_crew.Seal(occupant->refID, vehicle->refID, false)) {
			if (fresh) Log("sealed cab: seat %u %08X refused, registry full, the hull takes every round at it", seat, occupant->refID);
			return false;
		}
		if (fresh)
			Log("sealed cab: seat %u %08X sealed in %08X, %s", seat, occupant->refID, vehicle->refID,
				s_glassInstalled ? "hit only through an opening" : "every hit lands on the hull, no shots through broken glass");
		return true;
	}

	void UnsealOccupant(UInt32 occupantID, const char* reason)
	{
		UInt32 vehicle = s_crew.VehicleFor(occupantID);
		if (!vehicle) return;
		s_crew.Unseal(occupantID);
		Log("sealed cab: %08X unsealed from %08X (%s)", occupantID, vehicle, reason);
	}

	bool CanSealTarget() { return s_installed && SinkIntact(); }

	bool SealTarget(Actor* occupant, TESObjectREFR* vehicle)
	{
		if (!s_installed || !occupant || !vehicle || !SinkIntact()) return false;
		bool fresh = s_targets.VehicleFor(occupant->refID) != vehicle->refID;
		if (!s_targets.Seal(occupant->refID, vehicle->refID)) {
			if (fresh) Log("sealed cab: target %08X refused, registry full", occupant->refID);
			return false;
		}
		if (fresh)
			Log("sealed cab: target %08X sealed in %08X, %s", occupant->refID, vehicle->refID,
				s_glassInstalled ? "hit only through an opening" : "every hit lands on the hull, no shots through broken glass");
		static UInt32 s_blastsLogged = 0;
		UInt32 blasts = s_blastsShielded.load(std::memory_order_relaxed);
		if (blasts != s_blastsLogged) {
			s_blastsLogged = blasts;
			Log("sealed cab: %u blast knockdowns kept off sealed occupants", blasts);
		}
		static UInt32 s_magicLogged = 0;
		UInt32 magic = s_magicShielded.load(std::memory_order_relaxed);
		if (magic != s_magicLogged) {
			s_magicLogged = magic;
			Log("sealed cab: %u hit effects kept off sealed occupants", magic);
		}
		return true;
	}

	void UnsealTarget(UInt32 occupantID, const char* reason)
	{
		UInt32 vehicle = s_targets.VehicleFor(occupantID);
		if (!vehicle) return;
		s_targets.Unseal(occupantID);
		Log("sealed cab: target %08X unsealed from %08X (%s)", occupantID, vehicle, reason);
	}

	void Reset()
	{
		s_registry.Reset();
		s_crew.Reset();
		s_targets.Reset();
		Cover(0, 0, 0);
		s_admissions.Reset();
		s_admittedDriver = 0;
		s_admittedProjectile = nullptr;
		s_freshAction = nullptr;
	}

	static UInt32 CallTarget(UInt32 site)
	{
		return *(UInt8*)site == 0xE8 ? site + 5 + *(SInt32*)(site + 1) : 0;
	}

	void InitHooks(UInt32 mainThreadId)
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		s_mainThread = mainThreadId;
		static const UInt8 kHitMePrologue[6] = {0x53, 0x8B, 0xDC, 0x83, 0xEC, 0x08};
		bool detection = CallTarget(kDetectionSite) == kIsGhost;
		bool swing = CallTarget(kMeleeTargetSite) == kIsGhost;
		bool gate = CallTarget(kCombatGateSite) == kIsGhost;
		bool sink = std::memcmp((void*)kHitMe, kHitMePrologue, sizeof(kHitMePrologue)) == 0;
		if (!detection || !swing || !gate || !sink) {
			Log("sealed cab: unavailable, detection %u swing %u gate %u hitme %u unexpected bytes, closed cabs stay as before",
				detection ? 1u : 0u, swing ? 1u : 0u, gate ? 1u : 0u, sink ? 1u : 0u);
			return;
		}
		WriteRelCall(kDetectionSite, (UInt32)TargetGhost);
		WriteRelCall(kMeleeTargetSite, (UInt32)MeleeTargetGhost);
		WriteRelCall(kCombatGateSite, (UInt32)CombatGhostThunk);
		WriteRelJump(kHitMe, (UInt32)HitMeHook);
		SafeWrite8(kHitMe + 5, 0x90);
		s_installed = true;
		Log("sealed cab: hooks installed");
		static const UInt8 kHitMagicBytes[8] = {0x8B, 0x90, 0xD8, 0x03, 0x00, 0x00, 0xFF, 0xD2};
		static const UInt8 kHitMagicNops[3] = {0x90, 0x90, 0x90};
		bool hitMagic = std::memcmp((const void*)kHitMagicSite, kHitMagicBytes, sizeof(kHitMagicBytes)) == 0;
		if (hitMagic) {
			WriteRelCall(kHitMagicSite, (UInt32)HitMagic);
			SafeWriteBuf(kHitMagicSite + 5, (void*)kHitMagicNops, sizeof(kHitMagicNops));
		}
		bool blast = CallTarget(kBlastKnockdownSite) == 0x9B0D70 && CallTarget(kBlastEffectSite) == 0x726070
			&& s_blastKnockdown.ReplaceCall(kBlastKnockdownSite, (UInt32)BlastKnockdown)
			&& s_blastEffect.ReplaceCall(kBlastEffectSite, (UInt32)BlastEffectThunk);
		Log("sealed cab: hit magic %s, blast knockdown and effects %s",
			hitMagic ? "shielded" : "unavailable, unexpected bytes",
			blast ? "shielded" : "unavailable, unexpected bytes");
		bool glass = CallTarget(kAttackedBySite) == kIsGhost;
		for (UInt32 site : kInvulnerableSites) glass &= CallTarget(site) == kIsGhost;
		if (!glass) {
			Log("sealed cab: shots through broken glass unavailable, unexpected bytes");
			return;
		}
		for (UInt32 site : kInvulnerableSites) WriteRelCall(site, (UInt32)AdmittedGhost);
		WriteRelCall(kAttackedBySite, (UInt32)AdmittedGhost);
		s_glassInstalled = true;
		Log("sealed cab: shots through broken glass installed");
	}
}
