#pragma once

#include "dynamics/VertibirdGear.h"

class Actor;
class TESObjectREFR;
class TESForm;

//one persistent hull is the vehicle: appearance, collision, physics, activation
//and save identity all live on the placed container ref

namespace Drivables
{
	namespace OneBody
	{
		constexpr float kRestClearance = 3.0f;	//settled origin height above ground

		enum MountRightResult
		{
			kMountRightFailed,
			kMountRightUnchanged,
			kMountRightApplied
		};

		//seed conversion, called from the seen-vehicle scan: places the hull at
		//the creature's transform once and deletes the creature
		TESObjectREFR* Convert(Actor* veh);
		//per-frame pump: configures pending hulls and retires legacy creatures
		void Update(float dt);
		//activation routes the hull itself into the driving session
		bool BeginMount(TESObjectREFR* hull, TESObjectREFR* activator,
			UInt8 arg3, TESForm* arg4, UInt32 arg5);
		bool EnsureHull(TESObjectREFR* hull);
		bool ReadyForDrive(UInt32 hullRefID);
		//what ReadyForDrive is waiting on, for the log
		const char* Unready(UInt32 hullRefID);
		bool ReadyForParkedAction(UInt32 hullRefID);
		struct GearStatus
		{
			bool available = false;
			bool down = false;
			bool moving = false;
			//a clip holds the gear, a mesh nothing has posed sits as it was exported
			bool posed = false;
			bool desiredDown = false;
			VertibirdGear::Mode mode = VertibirdGear::kAuto;
		};
		bool ReadGearStatus(UInt32 hullRefID, GearStatus& status);
		VertibirdGear::Mode CycleGearOverride(UInt32 hullRefID);
		float GearMinimumGap(UInt32 hullRefID, bool* lockedDown = nullptr);
		void LogHullPositions();
		UInt32 HullFor(UInt32 legacyRefID);
		UInt32 ProfileFormForHull(UInt32 hullRefID);
		UInt32 ProfileFormForRef(TESObjectREFR* ref);
		bool IsHull(UInt32 refID);
		void ResetBaseRest(TESObjectREFR* hull);
		float MaxHealth(UInt32 hullRefID);
		float Health(UInt32 hullRefID);
		bool RepairHull(UInt32 hullRefID);
		bool RepairHull(UInt32 hullRefID, float healthToRestore);
		float Damage(UInt32 hullRefID, float amount, bool allowFire = true);
		bool CrushHull(UInt32 hullRefID);
		UInt32 TakeDestroyedHulls(UInt32* hullRefIDs, UInt32 capacity);
		float Repair(UInt32 hullRefID);
		bool Relocate(TESObjectREFR* hull, const NiVector3& position, float heading);
		//the hull takes the ground plane as well, pitch and roll in the recovery fit convention
		bool Relocate(TESObjectREFR* hull, const NiVector3& position, float heading, float pitch, float roll);
		bool Pose(TESObjectREFR* hull, const NiVector3& position, const float (&quaternion)[4]);
		bool RecoverParkedAircraft(TESObjectREFR* hull, const NiVector3& site, bool commit);
		//the landscape under a point of the hull's worldspace, read from the heightmap
		bool LandHeight(TESObjectREFR* hull, float x, float y, float* outZ);
		//the next site ringed out from the centre whose land is level under the wheels, the cursor carries the search on
		bool LevelGroundNear(TESObjectREFR* hull, const NiVector3& centre, unsigned& cursor, NiVector3& site);
		//a moving vehicle wakes a parked hull into real physics, settle re-parks it
		bool Bump(UInt32 hullRefID, float speed);
		//a trailer in tow wakes its hull the same way without the parked bump policy gate
		bool WakeHull(UInt32 hullRefID, float speed);
		//a delivered hull settles onto the ground once it has a body, on its first parked configure if it must wait
		bool SettleWhenConfigured(UInt32 hullRefID);
		//a hull an ai ride left goes on with the motion it had, havok units, once no session drives it
		void SettleAfterRide(UInt32 hullRefID, const float (&linear)[3], const float (&angular)[3]);
		//a thrown rider's ragdoll and the hull it left share a collision group until their bounds part
		void HoldApart(UInt32 hullRefID, Actor* rider);
		bool IsBumped(UInt32 refID);
		MountRightResult RightForMount(TESObjectREFR* hull);
		void ForgetHull(UInt32 hullRefID);
		//dismount keyframes the same body at its final transform
		void ReleaseParked();
		void RequestParkedDatum(UInt32 hullRefID);
		//re-evaluates every hull body's filter after layer pair re-asserts
		void RefreshFilters();
		//the player's own collision group on layer 37, sees the heightfield and statics, nothing else
		UInt32 WalkerProbeFilter();
		void BeginLoad();
		void OnPostLoad(bool succeeded);
		void Reset();
		//a mid-air save's hull must keep its altitude for the ride resume, the
		//ground datum would drag it to terrain before the mount claims it
		void MarkResumeHull(UInt32 refID);
		//save surface: the hull registry and per-hull health
		UInt32 HullCount();
		UInt32 CopyHullRefs(UInt32 profileLow, UInt32* refs, UInt32 capacity);
		UInt32 CopyHullRefsForProfile(UInt32 profileForm, UInt32* refs, UInt32 capacity);
		UInt32 CopyHullRefsAfter(UInt32 after, UInt32* refs, UInt32 capacity, bool includeDestroyed = false);
		void GetHullRecord(UInt32 index, UInt32& hullID, UInt32& profileFormID,
			float& hp);
		void ImportHull(UInt32 hullID, UInt32 profileFormID, float hp,
			UInt32 legacyActorID, UInt32 version);
		//legacy DRVO migration: registers the hull, condemns the creature
		void ImportPair(UInt32 creatureID, UInt32 hullID);
		//legacy persistence rows keyed by a migrated creature follow it to the hull
		UInt32 MigratedHullFor(UInt32 creatureID);
	}
}
