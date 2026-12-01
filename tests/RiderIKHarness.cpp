#include "../dynamics/RiderIK.h"

#include <cmath>
#include <cstdio>
#include <limits>

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static float Distance(const RiderIK::Vec3& a, const RiderIK::Vec3& b)
{
	return RiderIK::Length(RiderIK::Sub(a, b));
}

//where the end lands once the lower bone aims from the solved joint at the target
static RiderIK::Vec3 ChainEnd(const RiderIK::Vec3& joint, const RiderIK::Vec3& target,
	float lowerLength)
{
	RiderIK::Vec3 direction = RiderIK::Sub(target, joint);
	RiderIK::Normalize(direction);
	return RiderIK::AddScaled(joint, direction, lowerLength);
}

int main()
{
	using RiderIK::Vec3;
	const float upper = 30.0f;
	const float lower = 26.0f;
	//rest chain folded slightly at the joint, root at the origin, reaching +x
	Vec3 root = { 0, 0, 0 };
	Vec3 joint = { 20.0f, 0, 22.360680f };
	Vec3 end = { 46.0f, 0, 22.360680f };
	Vec3 forward = { 1, 0, 0 };
	Vec3 up = { 0, 0, 1 };
	Vec3 outward = { 0, 1, 0 };
	Vec3 pole = { 0, 40.0f, 0 };
	float nan = std::numeric_limits<float>::quiet_NaN();
	RiderIK::TwoBone solve;

	Vec3 target = { 48.0f, 0, 0 };
	Check(RiderIK::SolveTwoBone(root, joint, end, target, pole, outward, solve),
		"reachable target solves");
	Check(std::fabs(solve.solveDistance - 48.0f) < 0.001f,
		"reachable target keeps its distance");
	Check(std::fabs(Distance(root, solve.joint) - upper) < 0.01f,
		"joint stays one upper bone from the root");
	Check(Distance(ChainEnd(solve.joint, target, lower), target) < 0.01f,
		"reachable target puts the end on the target");
	Check(solve.joint.y > 0,
		"joint lands on the pole side");

	target = { 90.0f, 0, 0 };
	Check(RiderIK::SolveTwoBone(root, joint, end, target, pole, outward, solve),
		"unreachable target still solves");
	Check(std::fabs(solve.solveDistance - (upper + lower - 0.05f)) < 0.001f,
		"unreachable target clamps to upper+lower-0.05");
	Check(std::fabs(Distance(root, solve.joint) - upper) < 0.01f,
		"clamped joint keeps the upper bone length");

	target = { 1.0f, 0, 0 };
	Check(RiderIK::SolveTwoBone(root, joint, end, target, pole, outward, solve),
		"folded target still solves");
	Check(std::fabs(solve.solveDistance - (std::fabs(upper - lower) + 0.05f)) < 0.001f,
		"target inside the minimum reach clamps to |upper-lower|+0.05");

	//pole on the reach line, the fallback direction takes over
	target = { 48.0f, 0, 0 };
	Vec3 inlinePole = { 60.0f, 0, 0 };
	Check(RiderIK::SolveTwoBone(root, joint, end, target, inlinePole, up, solve)
		&& solve.joint.z > 0 && std::fabs(solve.joint.y) < 0.001f,
		"pole on the reach line falls back to the given direction");

	Vec3 zeroBone = { 0, 0, 0.01f };
	Check(!RiderIK::SolveTwoBone(root, zeroBone, end, target, pole, outward, solve),
		"a degenerate upper bone is rejected");
	Check(!RiderIK::SolveTwoBone(root, joint, end, root, pole, outward, solve),
		"a target on the root is rejected");
	Vec3 nanTarget = { nan, 0, 0 };
	Check(!RiderIK::SolveTwoBone(root, joint, end, nanTarget, pole, outward, solve),
		"nan target is rejected");
	Vec3 nanPole = { 0, nan, 0 };
	Check(!RiderIK::SolveTwoBone(root, joint, end, target, nanPole, outward, solve),
		"nan pole is rejected");

	//the arm and leg poles are the same offsets the rider used before extraction
	Vec3 shoulder = { 10.0f, 20.0f, 30.0f };
	Vec3 armPole = RiderIK::ArmPole(shoulder, forward, up, outward);
	Check(std::fabs(armPole.x - 2.0f) < 0.001f && std::fabs(armPole.y - 46.0f) < 0.001f
		&& std::fabs(armPole.z - 22.0f) < 0.001f,
		"arm pole sits back, out and down from the shoulder");
	Vec3 legPole = RiderIK::LegPole(shoulder, forward, up, outward);
	Check(std::fabs(legPole.x - 36.0f) < 0.001f && std::fabs(legPole.y - 25.0f) < 0.001f
		&& std::fabs(legPole.z - 26.0f) < 0.001f,
		"leg pole sits forward, a touch out and down from the hip");

	RiderIK::KickOffsets a, b;
	Check(RiderIK::KickFootOffsets(0.2199f, false, a) && RiderIK::KickFootOffsets(0.2201f, false, b)
		&& std::fabs(a.up - b.up) < 0.01f && std::fabs(a.forward - b.forward) < 0.01f
		&& std::fabs(a.side - b.side) < 0.01f,
		"kick path is continuous at phase 0.22");
	Check(RiderIK::KickFootOffsets(0.6199f, false, a) && RiderIK::KickFootOffsets(0.6201f, false, b)
		&& std::fabs(a.up - b.up) < 0.01f && std::fabs(a.forward - b.forward) < 0.01f
		&& std::fabs(a.side - b.side) < 0.01f,
		"kick path is continuous at phase 0.62");
	Check(RiderIK::KickFootOffsets(0, false, a)
		&& std::fabs(a.up - RiderIK::kPedalAnkleUp) < 0.01f
		&& std::fabs(a.forward - RiderIK::kPedalAnkleForward) < 0.01f,
		"kick path starts on the socket rest offsets");
	Check(RiderIK::KickFootOffsets(1.0f, false, a)
		&& std::fabs(a.up - RiderIK::kPedalAnkleUp) < 0.01f
		&& std::fabs(a.forward - RiderIK::kPedalAnkleForward) < 0.01f,
		"kick path returns to the socket at phase 1");
	Check(RiderIK::KickFootOffsets(0.4f, false, a) && a.up < RiderIK::kPedalAnkleUp - 8.0f,
		"kick foot drops to the ground mid sweep");
	Check(RiderIK::KickFootOffsets(0.5f, true, a) && a.side < 0
		&& RiderIK::KickFootOffsets(0.5f, false, b) && b.side > 0,
		"kick foot steps off on the rear foot's side");
	Check(!RiderIK::KickFootOffsets(-1.0f, false, a),
		"idle phase has no kick path");
	Check(!RiderIK::KickFootOffsets(nan, false, a),
		"nan kick phase is rejected");

	float floor = 0;
	Check(RiderIK::AnkleFloor(100.0f, floor) && std::fabs(floor - 108.0f) < 0.001f,
		"ankle floor sits eight units above the probed ground");
	Check(RiderIK::ClampAnkleZ(50.0f, floor) >= floor,
		"ankle below the floor is lifted onto it");
	Check(std::fabs(RiderIK::ClampAnkleZ(120.0f, floor) - 120.0f) < 0.001f,
		"ankle above the floor is untouched");
	bool floorHeld = true;
	for (float z = -200.0f; z <= 400.0f; z += 7.3f)
		if (RiderIK::ClampAnkleZ(z, floor) < floor) floorHeld = false;
	Check(floorHeld, "ankle floor never lets the target below floor");
	Check(!RiderIK::AnkleFloor(-100000.0f, floor),
		"unprobed ground has no ankle floor");
	Check(!RiderIK::AnkleFloor(nan, floor),
		"nan ground has no ankle floor");

	float yawL = 0, yawR = 0;
	RiderIK::StanceFootYaw(false, 1.0f, yawL, yawR);
	Check(std::fabs(yawL - 0.65f) < 0.001f && std::fabs(yawR - 0.35f) < 0.001f,
		"left rear stance turns the rear foot more than the front");
	RiderIK::StanceFootYaw(true, 1.0f, yawL, yawR);
	Check(std::fabs(yawL + 0.35f) < 0.001f && std::fabs(yawR + 0.65f) < 0.001f,
		"right rear stance mirrors the twist");
	RiderIK::StanceFootYaw(false, 0.5f, yawL, yawR);
	Check(std::fabs(yawL - 0.325f) < 0.001f && std::fabs(yawR - 0.175f) < 0.001f,
		"stance weight scales the foot yaw");

	if (failures) {
		std::printf("%d rider ik checks failed\n", failures);
		return 1;
	}
	std::puts("rider ik passed");
	return 0;
}
