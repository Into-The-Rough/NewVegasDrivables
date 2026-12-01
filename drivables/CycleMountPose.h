#pragma once

class Actor;

namespace Drivables {
	struct BicycleRider;
}

namespace Drivables::CycleMountPose {
	float SeatWeight(Actor* actor);
	float HandWeight(Actor* actor, bool left);
	//the rider's own transition, an npc rider's pack or the player's
	float SeatWeight(const BicycleRider& rider, Actor* actor);
	float HandWeight(const BicycleRider& rider, Actor* actor, bool left);
	void Arms(BicycleRider& rider, Actor* actor);
	void Legs(BicycleRider& rider, Actor* actor);
}
