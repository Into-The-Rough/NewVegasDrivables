#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/AiRideEnd.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/HorseMount.h"
#include "drivables/RideApi.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/RideTransitionInternal.h"
#include "drivables/SceneQueries.h"
#include "drivables/HorseCareAccess.h"

namespace Drivables::AiRideEnd
{
	static_assert(ResolveReason(kEnd_Stopped, true) == kEnd_Arrived, "end reason codes");
	static_assert(ResolveReason(kEnd_Stopped, false) == kEnd_Aborted, "end reason codes");
	static_assert(ResolveReason(kEnd_Robbed, true) == kEnd_Robbed, "end reason codes");
	static_assert(Careens(kEnd_DriverLost) && !Careens(kEnd_Wrecked), "end reason codes");

	static UInt32 s_exitOther = 0;
	void ExitOther(unsigned vehicleID) { s_exitOther = vehicleID; }

	Exit Place(Actor* rider, TESObjectREFR* vehicle, const Config& config,
		const NiVector3& lastRide, float heading, bool mountRight, bool exitClip, bool otherSide)
	{
		otherSide = otherSide || (vehicle && s_exitOther && vehicle->refID == s_exitOther);
		NiVector3 stand(0, 0, 0);
		float standYaw = 0;
		bool standValid = vehicle
			&& (config.livingMount ? vehicle->IsActor() && HorseMount::MountGroundPoint(vehicle, config, mountRight != otherSide, stand, standYaw)
								   : exitClip && RideTransition::StandingPoint(vehicle, stand, standYaw));
		const NiVector3& ride = vehicle ? vehicle->position : lastRide;
		Exit exit = Choose(standValid, {stand.x, stand.y, stand.z}, standYaw,
			{ride.x, ride.y, ride.z}, heading, config.exitSideOffset, otherSide);
		exit.at.z = StandHeight(rider, vehicle, exit.at.x, exit.at.y, exit.at.z);
		return exit;
	}

	float StandHeight(Actor* rider, TESObjectREFR* vehicle, float x, float y, float z)
	{
		TESObjectCELL* cell = vehicle && vehicle->parentCell ? vehicle->parentCell
			: rider                                          ? rider->parentCell
															 : nullptr;
		if (!cell || !cell->IsAttached()) return z;
		NiVector3 at = { x, y, z };
		GroundProbePolicy policy;
		policy.ignoreWater = true;
		float ground = 0, water = 0;
		bool hit = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
			{ at, VehicleFilterInfo(rider, LAYER_CAMERAPICK), vehicle, rider, &policy }, { &ground });
		bool wet = SceneQueries::ProbeWaterHeight(at, cell, water);
		return Settle(z, hit, ground, wet, water);
	}

	static void SetLifeStateOnly(Actor* mount, UInt32 state)
	{
		((void(__thiscall*)(Actor*, UInt32))kAddr_SetLifeState)(mount, state);
	}

	void LendMountLifeStateForSave()
	{
		if (!s_cfg.livingMount || !s_livingMountLifeStateSaved) return;
		TESObjectREFR* ref = ResolveVehicleRef();
		Actor* mount = ref && ref->IsActor() ? (Actor*)ref : nullptr;
		if (!mount || mount->GetDead() || mount->lifeState != Actor::kLifeState_Restrained) return;
		SetLifeStateOnly(mount, s_livingMountSavedLifeState);
		s_cur->livingMountLifeStateLent = true;
	}

	void HoldMountRestrained(Actor* mount)
	{
		bool lent = s_cur->livingMountLifeStateLent;
		s_cur->livingMountLifeStateLent = false;
		if (lent && mount->lifeState == s_livingMountSavedLifeState && !mount->GetDead()) {
			SetLifeStateOnly(mount, Actor::kLifeState_Restrained);
			return;
		}
		SetVehicleLifeState(mount, Actor::kLifeState_Restrained);
	}

	static bool SameSpace(TESObjectREFR* a, TESObjectREFR* b)
	{
		TESObjectCELL* ca = a->parentCell;
		TESObjectCELL* cb = b->parentCell;
		if (!ca || !cb) return false;
		if (ca->IsInterior() || cb->IsInterior()) return ca == cb;
		return ca->worldSpace && ca->worldSpace == cb->worldSpace;
	}

	Claimant ReadClaimant(unsigned long rideID)
	{
		Claimant claimant;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESForm* form = rideID ? LookupForm(rideID) : nullptr;
		TESObjectREFR* ride = form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR)
			? (TESObjectREFR*)form : nullptr;
		if (!player || !ride) return claimant;
		claimant.present = true;
		claimant.alive = !player->GetDead();
		claimant.riding = s_playerSession.driving;
		claimant.mounting = s_playerSession.transition.phase != 0;
		claimant.sameSpace = SameSpace(player, ride);
		float dx = ride->position.x - player->position.x;
		float dy = ride->position.y - player->position.y;
		float dz = ride->position.z - player->position.z;
		claimant.distance = sqrtf(dx * dx + dy * dy + dz * dz);
		return claimant;
	}

	bool HandoverStepOffRight(TESObjectREFR* mount, const Config& config, bool climbedRight)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		NiVector3 left, right;
		float leftYaw = 0, rightYaw = 0;
		if (!player || !mount || !HorseMount::MountGroundPoint(mount, config, false, left, leftYaw)
			|| !HorseMount::MountGroundPoint(mount, config, true, right, rightYaw)) return climbedRight;
		float lx = left.x - player->position.x, ly = left.y - player->position.y;
		float rx = right.x - player->position.x, ry = right.y - player->position.y;
		return StepOffRight(climbedRight, true,
			PlayerMountsRight(s_cfgGlobal.mountFromRight != 0, lx * lx + ly * ly, rx * rx + ry * ry));
	}

	void RestoreMountLifeState()
	{
		if (!s_cfg.livingMount || !s_livingMountLifeStateSaved) return;
		TESObjectREFR* ref = ResolveVehicleRef();
		Actor* mount = ref && ref->IsActor() ? (Actor*)ref : nullptr;
		if (mount && !mount->GetDead()) SetVehicleLifeState(mount, s_livingMountSavedLifeState);
	}
}
