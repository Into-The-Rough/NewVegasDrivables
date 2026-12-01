#include "../dynamics/HoverDynamics.h"
#include "../dynamics/DynamicsCore.h"

#include <cmath>
#include <cstdio>
#include <limits>

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tolerance)
{
	return std::fabs(a - b) <= tolerance;
}

static DrivingDynamics::AirborneAttitude RunStabilizedAttitude(float hz)
{
	DrivingDynamics::AirborneAttitude state;
	DrivingDynamics::BeginAirborneAttitude(state, 82.0f, 45.0f, 0, 0,
		true, true);
	DrivingDynamics::AirborneAttitudeInput input;
	input.horizontalSpeed = 35.0f;
	input.verticalSpeed = 3.0f;
	input.mass = 340.0f;
	input.wheelbase = 1.77f;
	input.track = 0.86f;
	input.inertiaScale = 1.70f;
	input.selfRighting = true;
	input.stabilized = true;
	float frame = 1.0f / hz;
	for (float time = 0; time < 0.8f - 0.000001f; time += frame) {
		input.dt = 0.8f - time < frame ? 0.8f - time : frame;
		if (!DrivingDynamics::AdvanceAirborneAttitude(state, input)) break;
	}
	return state;
}

int main()
{
	HoverDynamics::State motionState;
	HoverDynamics::PlanarMotion motion = HoverDynamics::AdvancePlanar(motionState,
		0, 0, 1, 0, 0, 0, 0.20f, 24, 5, 7, 1.5f, 68, 34, 18, 5);
	Check(motion.forward > 0.34f && motion.forward < 0.36f,
		"frame clamp bounds hover thrust");
	for (int i = 0; i < 120; i++)
		motion = HoverDynamics::AdvancePlanar(motionState, motion.forward, motion.left,
			1, 0, 0, 0.35f, 1.0f / 60.0f, 24, 5, 7, 1.5f, 68, 34, 18, 5);
	Check(motion.forward > 10, "hoverbike accelerates without tyre traction");
	Check(motion.headingDelta > 0 && motion.yawRate < 0,
		"left steering turns the heading left");
	Check(std::fabs(motion.left) > 0.01f,
		"heading change preserves lateral inertia");
	float lateral = std::fabs(motion.left);
	for (int i = 0; i < 120; i++)
		motion = HoverDynamics::AdvancePlanar(motionState, motion.forward, motion.left,
			0, 0, 0, 0, 1.0f / 60.0f, 24, 5, 7, 1.5f, 68, 34, 18, 5);
	Check(std::fabs(motion.left) < lateral, "lateral drift damps instead of tyre-snapping");
	HoverDynamics::PlanarMotion invalid = HoverDynamics::AdvancePlanar(motionState,
		std::numeric_limits<float>::quiet_NaN(), 0, 1, 0, 0, 0, 0.016f,
		24, 5, 7, 1.5f, 68, 34, 18, 5);
	Check(invalid.forward == 0 && invalid.left == 0 && motionState.yawRate == 0,
		"invalid planar input fails closed");

	HoverDynamics::State height60;
	HoverDynamics::State height120;
	for (int i = 0; i < 180; i++)
		HoverDynamics::AdvanceHeight(height60, true, true, 0.5f, 1.0f / 60.0f,
			32, 45, 13, 1.5f, 1.2f);
	for (int i = 0; i < 360; i++)
		HoverDynamics::AdvanceHeight(height120, true, true, 0.5f, 1.0f / 120.0f,
			32, 45, 13, 1.5f, 1.2f);
	Check(height60.height > 30 && height60.height < 34,
		"powered chassis settles around authored hover height");
	Check(Near(height60.height, height120.height, 0.15f),
		"hover height is frame-rate independent");
	for (int i = 0; i < 180; i++)
		HoverDynamics::AdvanceHeight(height60, false, true, 0, 1.0f / 60.0f,
			32, 45, 13, 1.5f, 1.2f);
	Check(height60.height < 0.1f, "unpowered bike settles onto its parked carrier");
	float before = height60.height;
	float after = HoverDynamics::AdvanceHeight(height60, true, true, 0,
		std::numeric_limits<float>::quiet_NaN(), 32, 45, 13, 1.5f, 1.2f);
	Check(after == before, "invalid height step leaves state unchanged");

	DrivingDynamics::AirborneAttitude stabilizedInitial;
	DrivingDynamics::BeginAirborneAttitude(stabilizedInitial,
		82.0f, 45.0f, 0, 0, true, true);
	DrivingDynamics::AirborneAttitude stabilized30 = RunStabilizedAttitude(30.0f);
	DrivingDynamics::AirborneAttitude stabilized120 = RunStabilizedAttitude(120.0f);
	Check(!stabilizedInitial.tumbling && !stabilized30.tumbling
		&& !stabilized120.tumbling,
		"hover attitude never enters free tumble");
	Check(std::fabs(stabilized120.pitch) < 40.0f
		&& std::fabs(stabilized120.roll) < 24.0f,
		"hover attitude restores a severe tilt toward upright");
	Check(Near(stabilized30.pitch, stabilized120.pitch, 0.05f)
		&& Near(stabilized30.roll, stabilized120.roll, 0.05f),
		"hover attitude stabilizer is frame-rate independent");

	std::printf("hover dynamics %s\n", failures ? "failed" : "passed");
	return failures ? 1 : 0;
}
