#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "drivables/RideContinuation.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/BicycleAudioState.h"
#include "audio/VehicleImpactProfile.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/HudApi.h"
#include "drivables/PlayerSeat.h"
#include "drivables/SpentRide.h"

namespace Drivables::SpentRide {
	static UInt32 s_ejectID = 0;
	static bool s_ejectFell = false;

	bool Holds(TESObjectREFR* ride, float dt)
	{
		if (!ride || !s_aiDriving || !IsAiBank(s_cur)) return false;
		VehicleSessionState& bank = *s_cur;
		if (bank.spentFuse > 0) {
			bank.spentFuse += dt;
			if (bank.spentFuse < kFuse) return true;
			if (s_ejectID == ride->refID) s_ejectID = 0;
			return false;
		}
		bool carried = PlayerSeat::Vehicle() == ride->refID;
		bool falling = IsVtolAircraft(bank.cfg) && bank.rotorAloft && bank.spentClock < kFallLongest;
		if (!falling && !carried) return false;
		if (!(bank.spentClock > 0)) {
			Log("spent ride: %08X hull spent %s, the player %s", ride->refID, falling ? "in the air, it comes down" : "on the ground",
				carried ? "aboard" : "not aboard");
			if (carried && falling) CornerMessage("The craft is lost. Jump, or ride it down.");
		}
		bank.spentClock += dt > 0 ? dt : 0.001f;
		if (falling) return true;
		//down, or never up: the player is put out and the fuse runs
		s_ejectID = ride->refID;
		s_ejectFell = bank.rotorFallAge < kCrashRecent;
		bank.spentFuse = 0.001f;
		Log("spent ride: %08X is down after %.1f s, the player gets out", ride->refID, bank.spentClock);
		return true;
	}

	bool Ejects(UInt32 rideID, bool& fell)
	{
		if (!rideID || s_ejectID != rideID) return false;
		fell = s_ejectFell;
		s_ejectID = 0;
		return true;
	}

	void Reset() { s_ejectID = 0; }
}
