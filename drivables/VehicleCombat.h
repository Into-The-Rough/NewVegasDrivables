#pragma once
#include "SpawnRetirement.h"

struct NVSESerializationInterface;

namespace Drivables
{
	namespace CombatSurrogatePolicy { struct Identity; }
	enum CombatProxyReason : UInt8 {
		kCombatProxy_Event = 1,
		kCombatProxy_Reconcile = 2,
		kCombatProxy_Ram = 4,
		kCombatProxy_Watch = 8
	};
	extern UInt32 s_combatProxyCount;
	extern UInt32 s_combatProxyDropped;
	extern float s_combatProxyTimer;
	extern bool s_combatProxyFirstScan;
	extern bool s_combatProxyReleasing;
	void QueueCombatProxy(UInt32 refID, UInt8 reason);
	void ProvokeRider(UInt32 refID, UInt8 reason);
	void UpdateRiderProvocations(float dt);
	void UpdateCombatProxy(Actor* veh, float dt);
	void ReleaseCombatProxy(Actor* veh, PlayerCharacter* pc);
	bool CombatHullShotDamage(TESObjectREFR* hitRef, Projectile* proj);
	bool CombatHullFlameDamage(TESObjectREFR* hitRef, Projectile* proj);
	float CombatHullMeleeDamage(TESObjectREFR* hitRef, Actor* attacker, float* partDamage = nullptr);
	//a hit the engine computed against a sealed driver, spent on their hull
	float CombatHullHitDamage(TESObjectREFR* hitRef, Actor* attacker, float rawDamage);
	float HullCombatRadius(TESObjectREFR* hull, bool authoredBounds);
	Actor* ResolveSurrogate();
	void UpdateCombatSurrogate(TESObjectREFR* hull, float dt, bool seatsRider);
	void PostRiderDetectionEvent(TESObjectREFR* hull, bool loud, float dt);
	void ReleaseCombatSurrogate(PlayerCharacter* pc);
	//one surrogate per ai bank, its enemies are steered from the sky-parked driver
	//onto the ride's combat actor, handed back to the driver when the ride ends
	void UpdateAiCombatSurrogate(UInt32 bank, TESObjectREFR* hull, Actor* driver, float dt, bool seatsDriver);
	void ReleaseAiCombatSurrogate(UInt32 bank, Actor* driver);
	void ResetCombatSurrogate();
	void PrepareCombatSurrogateReset(bool liveWorld);
	void SaveCombatSurrogates(NVSESerializationInterface* ser);
	void CombatSurrogateDeletionSubmitted(const CombatSurrogatePolicy::Identity& identity);
	void LoadCombatSurrogates(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void CombatSurrogateSweep(float dt);
	bool IsCombatSurrogate(UInt32 refID);
	//the hull a live combat surrogate stands in for, 0 for any other actor
	UInt32 CombatSurrogateHull(UInt32 refID);
	//the same from the published active table by pointer, safe off the main thread
	UInt32 ActiveSurrogateHull(const TESObjectREFR* actor);
	void LogCombatActorState(UInt32 refID, const char* reason);
	void AdjustExposedRiderAimPoint(Actor* actor, NiVector3& point);
	//an ai pilot inside a closed cabin, its capsule parks above the hull
	bool EnclosedAiPilot(UInt32 refID);
	//the driver of an ai ride that is hunting the player's ride, a lock target whatever its faction
	bool HostileRideDriver(UInt32 refID);
	//muzzle speed assumed for the nose gun's lead, game units per second
	float GunLeadSpeed();
	//a guided missile struck this hull: an aircraft takes the direct hit damage on top of the blast
	void MissileHullHit(UInt32 hullID, UInt32 targetID);
	//launch speed for every ship missile, game units per second, 0 keeps the projectile's own
	float ShipMissileSpeed();
	void InstallCombatSurrogateHooks();
	bool GlassHitCheck(TESObjectREFR* veh, const NiVector3& pos);
	bool GlassHitCheckNearby(const NiVector3& pos);
	void ResetDriveByFire();
	bool DriveByArmed(PlayerCharacter* pc);
	void UpdateDriveByFire(PlayerCharacter* pc, float dt, bool suppressAim);
	enum RunOverMode : UInt8 {
		kRunOver_Damage,
		kRunOver_RagdollOnly,
		kRunOver_Mount
	};
	void UpdateRunOver(TESObjectREFR* veh, float dt, RunOverMode mode);
}
