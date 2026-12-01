#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "VehicleInspection.h"
#include "VehicleInspectionAccess.h"
#include "RideApi.h"
#include "VehicleServiceSnapshot.h"
#include "VehicleProfiles.h"
#include "VehiclePersistence.h"
#include "EngineDemandAccess.h"
#include "SceneApi.h"
#include "SeatOccupancy.h"
#include "HorseStaminaRuntime.h"
#include "OneBody.h"
#include "dynamics/HavokBody.h"
#include <cmath>

namespace Drivables
{
	TESObjectREFR* ApiResolveVehicle(UInt32 vehRefID)
	{
		TESForm* form = LookupForm(vehRefID);
		return form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR)
			? (TESObjectREFR*)form : nullptr;
	}

	float VehicleBaseHealth(TESObjectREFR* veh)
	{
		if (!veh) return 0;
		if (veh->IsActor()) {
			float base = ((Actor*)veh)->avOwner.GetBaseActorValue(kAVCode_Health);
			return base > 0 ? base : 100.0f;
		}
		return OneBody::IsHull(veh->refID) ? OneBody::MaxHealth(veh->refID) : 100.0f;
	}

	float VehicleCurrentHealth(TESObjectREFR* veh)
	{
		if (!veh) return 0;
		if (veh->IsActor()) return ((Actor*)veh)->avOwner.GetActorValue(kAVCode_Health);
		return OneBody::IsHull(veh->refID) ? OneBody::Health(veh->refID)
			: VehicleBaseHealth(veh);
	}

	bool ActorIsDriving(UInt32 actorRefID)
	{
		auto ride = VehicleInspectionAccess::ActorRideFor(actorRefID);
		return ride.vehicleID && !ride.livingMount;
	}

	bool ActorIsRiding(UInt32 actorRefID)
	{
		auto ride = VehicleInspectionAccess::ActorRideFor(actorRefID);
		return ride.vehicleID && ride.livingMount;
	}

	TESObjectREFR* ResolveDrivable(UInt32 refID)
	{
		TESObjectREFR* ref = refID ? ApiResolveVehicle(refID) : nullptr;
		return ref && !ref->IsDeleted() && ref->baseForm && ProfileForVehicle(ref) ? ref : nullptr;
	}

	bool IsDrivableRef(UInt32 refID)
	{
		return ResolveDrivable(refID) != nullptr;
	}

	UInt32 ActorVehicle(UInt32 actorRefID)
	{
		TESForm* actor = actorRefID ? LookupForm(actorRefID) : nullptr;
		if (!actor || !actor->IsActor() || ((Actor*)actor)->IsDeleted()) return 0;
		auto ride = VehicleInspectionAccess::ActorRideFor(actorRefID);
		UInt32 vehicleID = ride.vehicleID ? ride.vehicleID : SeatOccupancy::OccupantVehicle(actorRefID);
		return IsDrivableRef(vehicleID) ? vehicleID : 0;
	}

	UInt32 VehicleDriver(UInt32 vehicleRefID)
	{
		if (!IsDrivableRef(vehicleRefID)) return 0;
		return VehicleInspectionAccess::DriverForVehicle(vehicleRefID);
	}

	float VehicleSpeed(UInt32 refID)
	{
		TESObjectREFR* vehicle = ResolveDrivable(refID);
		if (!vehicle || !vehicle->parentCell || !GetVehicleNode(vehicle)) return -1;
		VehicleInspectionAccess::Motion motion;
		if (!VehicleInspectionAccess::ReadMotion(refID, motion)) return OneBody::IsBumped(refID) ? -1 : 0;
		float speed = motion.scalarSpeed
			? fabsf(motion.speed) / HavokBody::kMetresToGame
			: sqrtf(motion.vx * motion.vx + motion.vy * motion.vy);
		return std::isfinite(speed) ? speed : -1;
	}

	bool VehicleEngineRunning(UInt32 refID)
	{
		TESObjectREFR* vehicle = ResolveDrivable(refID);
		Config* profile = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		if (!profile || !IsMotorized(*profile)) return false;
		VehicleInspectionAccess::Motion motion;
		return VehicleInspectionAccess::ReadMotion(refID, motion) && motion.engineRunning;
	}

	bool VehicleWrecked(UInt32 refID)
	{
		TESObjectREFR* vehicle = ResolveDrivable(refID);
		if (!vehicle) return false;
		return vehicle->IsActor() ? ((Actor*)vehicle)->GetDead()
			: OneBody::IsHull(refID) && OneBody::Health(refID) <= 0;
	}

	float VehicleCondition(UInt32 refID)
	{
		TESObjectREFR* vehicle = ResolveDrivable(refID);
		return vehicle ? (float)VehicleServicePolicy::ConditionPercent(
			VehicleCurrentHealth(vehicle), VehicleBaseHealth(vehicle)) : -1;
	}

	float VehicleFuelCapacity(UInt32 refID)
	{
		TESObjectREFR* vehicle = ResolveDrivable(refID);
		Config* profile = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		return profile && profile->fuelOn && std::isfinite(profile->fuelCap) && profile->fuelCap > 0
			? profile->fuelCap : -1;
	}

	float HorseStaminaForRef(UInt32 refID)
	{
		TESObjectREFR* horse = ResolveDrivable(refID);
		Config* profile = horse ? ProfileForVehicle(horse) : nullptr;
		if (!horse || !horse->IsActor() || !profile->livingMount) return -1;
		if (!profile->mountStamina) return kHorseStaminaCapacity;
		auto status = VehicleInspectionAccess::MountStatusFor(refID);
		float current = status.staminaInitialized
			? status.stamina : HorseStaminaRuntime::Resting((Actor*)horse, *profile, nullptr);
		return std::isfinite(current) ? HorseStamina::Clamp(current, 0, kHorseStaminaCapacity) : -1;
	}

	bool HorsePanicking(UInt32 refID)
	{
		TESObjectREFR* horse = ResolveDrivable(refID);
		Config* profile = horse ? ProfileForVehicle(horse) : nullptr;
		if (!horse || !horse->IsActor() || !profile->livingMount) return false;
		auto status = VehicleInspectionAccess::MountStatusFor(refID);
		return status.panicking;
	}

	float VehicleHealth(UInt32 vehRefID)
	{
		if (OneBody::IsHull(vehRefID)) return OneBody::Health(vehRefID);
		TESObjectREFR* veh = ApiResolveVehicle(vehRefID);
		if (veh && veh->IsActor() && ProfileForVehicle(veh))
			return ((Actor*)veh)->avOwner.GetActorValue(kAVCode_Health);
		return -1.0f;
	}

	float MountStaminaFraction(UInt32 vehRefID)
	{
		float stamina = HorseStaminaForRef(vehRefID);
		return stamina < 0 ? -1.0f : stamina / kHorseStaminaCapacity;
	}

	float VehicleFuel(UInt32 vehRefID)
	{
		TESObjectREFR* veh = ApiResolveVehicle(vehRefID);
		Config* profile = veh ? ProfileForVehicle(veh) : nullptr;
		if (!profile) return -1.0f;
		return Persist(vehRefID, *profile).fuel;
	}

	VehicleType VehicleTypeForRef(UInt32 refID)
	{
		TESObjectREFR* vehicle = ResolveDrivable(refID);
		Config* config = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		if (!config) return kVehicleInvalid;
		if (config->livingMount) return kVehicleHorse;
		if (config->fixedWing) return kVehicleAircraft;
		if (config->boat) return kVehicleBoat;
		switch (VehicleClassFor(*config)) {
			case VehicleServicePolicy::kMotorcycle: return kVehicleMotorcycle;
			case VehicleServicePolicy::kHumanPoweredRide: return kVehiclePedal;
			case VehicleServicePolicy::kHoverVehicle: return kVehicleHover;
			case VehicleServicePolicy::kAircraft: return kVehicleAircraft;
			default: return kVehicleRoad;
		}
	}
}
