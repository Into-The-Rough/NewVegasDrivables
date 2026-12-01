#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "RideBoarding.h"
#include "VehicleProfiles.h"
#include "HorseMount.h"
#include "ReferenceMoveApi.h"
#include "SceneApi.h"
#include "AiRideEnd.h"

namespace Drivables::RideBoarding
{
	RideBoardingPolicy::Spot DriverSpot(TESObjectREFR* vehicle, Actor* driver)
	{
		if (!vehicle) return {};
		Config* profile = vehicle->IsActor() ? ProfileForVehicle(vehicle) : nullptr;
		bool livingMount = profile && profile->livingMount;
		RideBoardingPolicy::Spot mountPoint;
		bool sceneCurrent = false;
		if (livingMount) {
			NiVector3 feet;
			float yaw = 0;
			if (HorseMount::MountGroundPoint(vehicle, *profile, false, feet, yaw))
				mountPoint = { feet.x, feet.y, feet.z, yaw, true };
			NiNode* root = vehicle->GetRefNiNode();
			sceneCurrent = root && RideBoardingPolicy::SceneCurrent(root->m_transformWorld.translate.x,
				root->m_transformWorld.translate.y, root->m_transformWorld.translate.z,
				vehicle->position.x, vehicle->position.y, vehicle->position.z);
		}
		RideBoardingPolicy::Spot spot = RideBoardingPolicy::Choose(livingMount, mountPoint, sceneCurrent,
			vehicle->position.x, vehicle->position.y, vehicle->position.z, vehicle->rotation.z);
		if (spot.valid && spot.groundUnknown)
			spot.z = AiRideEnd::StandHeight(driver, vehicle, spot.x, spot.y, spot.z);
		return spot;
	}

	bool PlaceDriver(Actor* driver, TESObjectREFR* vehicle)
	{
		if (!driver || !vehicle) return false;
		RideBoardingPolicy::Spot spot = DriverSpot(vehicle, driver);
		if (!spot.valid) return false;
		MoveToRef(driver, vehicle, spot.x - vehicle->position.x, spot.y - vehicle->position.y,
			spot.z - vehicle->position.z);
		SetAngleZ(driver, 0, 0, spot.yaw);
		return true;
	}

	void MoveLateDriver(Actor* driver, TESObjectREFR* vehicle)
	{
		if (driver && vehicle && !PlaceDriver(driver, vehicle)) MoveToRef(driver, vehicle, 0, 0, 60.0f);
	}
}
