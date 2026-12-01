#pragma once

namespace Drivables::MotorcycleWhip {
	//per frame for the live session, the bars throw the tail out while every wheel is clear
	void Update(float dt);
	//at the landing commit, a tail still out or a sideways touchdown starts the tank slapper
	void Land(float sideslip);
	float Yaw();
	float Roll();
	float SteerWobble();
	void Reset();
}
