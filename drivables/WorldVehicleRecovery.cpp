#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "WorldVehicleRecovery.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "Log.h"

namespace Drivables::WorldVehicleRecovery
{
	bool RecoverHighwayman(TESObjectREFR* vehicle, bool commit)
	{
		if (!vehicle || vehicle->IsDeleted() || !vehicle->GetDisabled()
			|| vehicle->GetRefNiNode() || VehicleBusy(vehicle->refID)) return false;
		if (!commit) return true;
		NiVector3 at(28000, -58000, 6067);
		//disabled, unloaded ref: the next native enable builds its scene at this saved pose
		ThisCall<UInt32>(kAddr_SetLocationOnReference, vehicle, &at);
		SetAngleZ(vehicle, 0, 0, 0);
		Log("distribution: restored Highwayman %08X to %.2f/%.2f/%.2f", vehicle->refID, at.x, at.y, at.z);
		return true;
	}
}
