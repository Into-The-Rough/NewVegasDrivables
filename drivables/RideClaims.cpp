#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/RideClaims.h"
#include "drivables/HorseTakeover.h"
#include "drivables/HorseCareAccess.h"
#include "drivables/Log.h"

namespace Drivables::RideClaims
{
	bool HandoverPending(unsigned long rideID)
	{
		if (!rideID) return false;
		if (HorseTakeover::Reserved(rideID)) return true;
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (s_aiSessions[i].driving && s_aiSessions[i].aiHandoverMountID == rideID) return true;
		return false;
	}

	bool PlayerClaims(unsigned long rideID)
	{
		return rideID && (HandoverPending(rideID) || HorseCareMounting(rideID));
	}

	void DropHandovers(unsigned long keepRideID)
	{
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			VehicleSessionState& bank = s_aiSessions[i];
			if (!bank.aiHandoverMountID || bank.aiHandoverMountID == keepRideID) continue;
			Log("rob: handover of %08X dropped, the player takes another ride", bank.aiHandoverMountID);
			bank.aiHandoverMountID = 0;
			bank.aiHandoverRob = false;
		}
	}
}
