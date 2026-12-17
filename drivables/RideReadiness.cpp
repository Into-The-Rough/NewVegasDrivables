#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "RideReadiness.h"
#include "RideRequestsAccess.h"
#include "AiVehiclePolicy.h"
#include "VehicleProfiles.h"
#include "VehicleAccess.h"
#include "VehicleWaterRuntime.h"
#include "DriverSeatApi.h"
#include "SceneApi.h"
#include "OneBody.h"
#include "Trailer.h"
#include "VehicleRecovery.h"

namespace Drivables
{
	static AiVehiclePolicy::VehicleKind AiVehicleKind(TESObjectREFR* veh)
	{
		//living mounts stay out of the vehicle form registry, to the ai they are
		//plain actor rides
		return AiVehiclePolicy::Classify(
			IsRegisteredVehicleActor(veh) || IsLivingMountActor(veh),
			veh && OneBody::IsHull(veh->refID));
	}

	bool AiVehicleAlive(TESObjectREFR* veh)
	{
		AiVehiclePolicy::VehicleKind kind = AiVehicleKind(veh);
		bool actorDead = kind == AiVehiclePolicy::kLegacyActor
			&& ((Actor*)veh)->GetDead();
		float hullHealth = kind == AiVehiclePolicy::kOneBodyHull
			? OneBody::Health(veh->refID) : 0;
		return veh && veh->parentCell
			&& AiVehiclePolicy::Alive(kind, actorDead, hullHealth);
	}

	bool AiVehicleReady(TESObjectREFR* veh)
	{
		AiVehiclePolicy::VehicleKind kind = AiVehicleKind(veh);
		bool alive = AiVehicleAlive(veh);
		if (!alive || !veh->parentCell->IsAttached()) return false;
		//a rig waits for its trailer to be laid on the hitch, it never starts off stretched
		return AiVehiclePolicy::PendingReady(kind, true, GetVehicleNode(veh) != nullptr,
				   kind != AiVehiclePolicy::kOneBodyHull
					   || (OneBody::ReadyForDrive(veh->refID) && !MountRightWaits(veh)))
			&& !Trailer::Laying(veh->refID);
	}

	const char* AiVehicleUnready(TESObjectREFR* veh)
	{
		if (!veh) return "no reference";
		if (!veh->parentCell) return "no cell";
		if (!veh->parentCell->IsAttached()) return "cell not attached";
		if (veh->GetDisabled()) return "disabled";
		if (!AiVehicleAlive(veh)) return "not alive";
		if (!GetVehicleNode(veh)) return veh->GetRefNiNode() ? "no vehicle node in its model" : "its model is not loaded";
		if (AiVehicleKind(veh) == AiVehiclePolicy::kOneBodyHull) {
			if (!OneBody::ReadyForDrive(veh->refID)) return OneBody::Unready(veh->refID);
			if (MountRightWaits(veh)) return "waiting to be righted";
		}
		return Trailer::Laying(veh->refID) ? "its trailer is being laid" : "nothing";
	}

	bool AiDriverReady(UInt32 driverID)
	{
		if (!driverID) return true;
		TESForm* form = LookupForm(driverID);
		Actor* driver = form && form->IsActor() ? (Actor*)form : nullptr;
		if (!driver || driver->IsDeleted() || driver->GetDisabled()
			|| !driver->parentCell || !driver->parentCell->IsAttached()
			|| driver->GetDead() || driver->GetHasKnockedState() || !driver->baseProcess)
			return false;
		//getanimdata returns process +0x1c0 or null; it does not load the skeleton
		AnimData* animData = driver->baseProcess->GetAnimData();
		return driver->GetRefNiNode() && animData && animData->nSceneRoot;
	}

	bool VehicleCanDrive(TESObjectREFR* veh, const Config* profile)
	{
		NiVector3 seatLocal;
		bool seated = profile && (profile->bodyIdleLow != 0 || ResolveDriverBodySeat(veh, seatLocal));
		return AiVehiclePolicy::CanDrive(profile != nullptr && !profile->fixedWing, profile && profile->havokDrive,
			profile && HasExposedRider(*profile), seated, profile && profile->livingMount);
	}

	const char* RideRefusal(TESObjectREFR* veh)
	{
		if (veh && !veh->IsActor()) OneBody::EnsureHull(veh);
		Config* p = ProfileForVehicle(veh);
		//the seated body comes from the profile's own idle or from the driver body's
		//seat table with the chair idle, the hopper ball sits the way the player does
		if (!VehicleCanDrive(veh, p))
			return p && HasExposedRider(*p) ? "The driver needs a saddle pose."
				: "This vehicle cannot drive itself.";
		if (!AiVehicleAlive(veh)) return "This vehicle cannot drive itself.";
		if (const char* fault = VehicleAccess::Fault(veh->refID)) return fault;
		if (IsVehicleLocked(veh->refID)) return "This vehicle is locked.";
		if (p && VehicleWaterRuntime::MountBlocked(veh, *p))
			return IsMotorized(*p) ? "The engine is flooded."
				: "You cannot ride while submerged.";
		auto claim = RideRequestsAccess::ClaimForVehicle(veh->refID);
		if (claim == RideRequestsAccess::Claim::Player) return "You are driving this one.";
		if (claim == RideRequestsAccess::Claim::Other) return "Someone is already driving this one.";
		return nullptr;
	}
}
