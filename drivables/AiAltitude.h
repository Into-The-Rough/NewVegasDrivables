#pragma once

namespace Drivables::AiAltitude
{
	struct Input
	{
		float z = 0;				//hull height, game units
		float groundZ = 0;			//ground under the hull, game units
		bool groundValid = false;
		float targetZ = 0;			//height to hold, game units
		bool targetValid = false;
		float minGap = 300.0f;		//never closer to the ground than this
		float cruiseGap = 900.0f;	//height above ground with no target
		float climbRate = 12.0f;	//m/s ceiling on the command
		bool land = false; //the pilot sets the craft down where it is
		float dt = 0;
	};
	//vertical speed command in m/s for the flight planner, spooled like the player's keys
	void Command(float& command, const Input& in);
	//the command read as the player's climb and descend keys: rotors spool for flight on a climb
	constexpr float kKeyCommand = 0.5f;
	inline bool Climbs(float command) { return command > kKeyCommand; }
	inline bool Sinks(float command) { return command < -kKeyCommand; }
	//a craft set down, or one whose rotors are not at flight speed, stays put until it has lifted clear
	inline bool Grounded(bool wasGrounded, bool landing, bool rotorsIdle, bool groundValid, float gap, float minGap)
	{
		if (landing || rotorsIdle) return true;
		return wasGrounded && groundValid && gap < minGap;
	}
}
