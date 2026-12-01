#pragma once

//experimental ai drive-by: while a chasing session hunts a target, the seated
//driver periodically fires a weapon at it, default off via DrivablesDriveBy.ini

class TESObjectREFR;
class Actor;

namespace Drivables
{
	namespace DriveBy
	{
		void Init();
		//called per frame by the integrator under the chasing session's bank scope,
		//driver may be null (ghost ride never fires), target resolved by the caller
		void UpdateForSession(TESObjectREFR* veh, Actor* driver, TESObjectREFR* target, float dt);
		void Forget(UInt32 vehID);
		void Reset();
	}
}
