#pragma once
//the player's ride state written into the DrvState quest so records and scripts can read it

namespace Drivables::DriveState {
	enum Kind : int {
		kFoot = 0,
		kGround = 1,
		kAir = 2,
		kWater = 3,
		kMount = 4
	};

	struct Sample {
		int kind = kFoot;
		bool airborne = false;
		float altitude = 0; //game units above the ground, 0 when unmeasured
		float speed = 0; //m/s
		UInt32 rideID = 0;
	};

	//written at once when the ride or its kind changes and once a second otherwise
	void Update(const Sample& sample, float dt);
	void Init();
	void OnPostLoad();
}
