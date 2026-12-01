#pragma once

//what is left in the tank of a ride the player takes from traffic: its last rider ran it nearly dry

namespace Drivables::CapturedFuel {
	//the share of a full tank left for a roll in [0,1), below 0 when the rule is off
	inline float Share(float least, float most, float roll)
	{
		if (!(least >= 0) || least > 1) return -1;
		if (!(most >= least) || most > 1) most = least;
		return least + (most - least) * roll;
	}

	//what the tank holds after the player takes the ride, never more than it held
	inline float Left(float fuel, float capacity, float share)
	{
		if (share < 0 || !(capacity > 0)) return fuel;
		float left = capacity * share;
		return fuel > left ? left : fuel;
	}

	//[Traffic] fCapturedFuelMin and fCapturedFuelMax
	void ReadSettings(const char* path);
	//the player gets into a ride, called before the ride is recorded as theirs
	void PlayerMounts(UInt32 vehRefID);
}
