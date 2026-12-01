#pragma once

class TESObjectREFR;

//a stream of mist that rides with the rear wheels of anything rolling over wet ground
namespace Drivables::WheelSpray {
	//where a wheel meets the ground, along the vehicle's heading and to its side from its origin
	struct Wheel {
		float forward = 0, lateral = 0, ground = 0, support = 0;
	};

	void Update(TESObjectREFR* vehicle, const Wheel* wheels, unsigned count, float heading, float speed, float dt);
	//once a frame, runs the clock and refills the budget every vehicle draws on
	void Tick(float dt);
	void Reset();
}
