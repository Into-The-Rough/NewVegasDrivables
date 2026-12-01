#pragma once

class TESObjectREFR;
namespace FlightPlanner { struct State; }
namespace Drivables
{
	struct Config;
	namespace DashboardRuntime
	{
		struct Frame
		{
			const Config& config;
			const FlightPlanner::State& flight;
			UInt32 vehicleID;
			float speed, rpm, heading, throttle;
			int gear;
			bool mountComplete, engineOn, starting, gunStowed, boost, boostBlocked;
			bool flightAuthority, flightCommandValid;
			float missileCooldown;
			float turretYaw;		//radians from the hull, positive left
			float gunReload;		//0..1, 1 ready
		};

		void Update(TESObjectREFR* vehicle, float dt, const Frame& frame);
		void Reset();
		void Hide();
		void BeginBoot(bool enabled);
		void ResetLog();
		void ResetWeapons();
		//cue text is a static literal owned by the caller
		void MissileCue(const char* text, float duration);
	}
}
