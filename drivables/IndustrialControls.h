#pragma once
#include "DriveActions.h"
class TESObjectREFR;
namespace Drivables::IndustrialControls
{
	enum class Guide { None, Cleaner, LoaderTravel, LoaderWork, LoaderStowing, LoaderBlocked };
	Guide CurrentGuide(UInt32 vehicleID);
	void Input(TESObjectREFR* vehicle, float dt, DriveActions& actions, bool powered, bool playerReady, float forwardSpeed);
	void Stop(UInt32 vehicleID);
	void Reset();
	void Pause();
}
