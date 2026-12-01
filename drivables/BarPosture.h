#pragma once

struct NiVector3;
struct NiMatrix33;

namespace Drivables {
	struct BicycleRider;
}

//a rider holding bars: the chest squares to them, both collar bones share the reach, the elbows fold on their hinge
namespace Drivables::BarPosture {
	//before the arms solve, with the collar bones as the clip left them. held is the hands' share on the bars
	void SquareChest(BicycleRider& rider, const NiVector3& gripL, const NiVector3& gripR, const NiVector3& up, float held);
	void ShareCollar(BicycleRider& rider, bool left, const NiVector3& grip);
	//once the arm has reached its grip. handWorld is the rotation the hand keeps, its own when null
	void SeatArm(BicycleRider& rider, bool left, const NiMatrix33* handWorld);
	void Trace();
}
