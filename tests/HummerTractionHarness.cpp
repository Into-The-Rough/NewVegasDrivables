#define main FleetCalibrationMain
#include "FleetCalibration.cpp"
#undef main
#include "../drivables/ConfigKeys.h"
#include "../drivables/ProfileConfig.h"
#include <cassert>

void Log(const char*, ...) {}

struct TractionResult
{
	float spin = 0;
	float acceleration = 0;
	float frontTorque = 0;
	float rearTorque = 0;
	float rpm = 0;
};

static TractionResult HoldSpeed(const Parameters& p, float speed, float direction,
	unsigned mask, bool splitGrip, float dt)
{
	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = dt;
	input.integrate = input.drivetrain = input.positivePowerAllowed = input.engineOn = true;
	input.throttle = 1;
	input.driveDirection = direction;
	SetSupport(input, p, 2);
	for (int w = 0; w < kPatchCount; ++w) {
		input.hit[w] = input.supported[w] = (mask & (1u << w)) != 0;
		input.support[w] = input.supported[w] ? 1.f : 0;
		if (splitGrip && w % 2 == 0) input.surfaceFriction[w] = .2f;
	}
	TractionResult result;
	unsigned samples = 0;
	for (int frame = 0; frame < int(5 / dt); ++frame) {
		//native havok reads body velocity back each frame; a blocked truck cannot
		//use the previous planar prediction as evidence that it accelerated
		state.forward = speed;
		state.left = state.yawRate = 0;
		input.loadTargetLong = state.contactAccelerationLong;
		assert(StepFrame(state, p, input));
		assert(!state.nanCount && !state.negativeLoadCount && !state.capacityCount);
		float torque = 0;
		for (int w = 0; w < kPatchCount; ++w) {
			torque += state.driveTorque[w];
			assert(state.patch[w].utilization < 1.0001f);
			if (p.allWheelDrive && p.tractionControl && !input.supported[w]
				&& direction * state.axleTorque > .01f)
				assert(std::fabs(state.driveTorque[w]) < .01f);
		}
		assert(std::fabs(torque - state.axleTorque) < .05f);
		if (frame * dt < 2) continue;
		++samples;
		result.acceleration += direction * state.contactAccelerationLong;
		result.frontTorque += direction * (state.driveTorque[0] + state.driveTorque[1]);
		result.rearTorque += direction * (state.driveTorque[2] + state.driveTorque[3]);
		result.rpm += OmegaToRPM(state.engineOmega);
		for (int w = 0; w < kPatchCount; ++w) {
			if (!input.supported[w]) continue;
			float radius = w < 2 ? p.wheelRadiusF : p.wheelRadiusR;
			float spin = direction * (state.patch[w].wheelOmega * radius - state.patch[w].velocityLong);
			result.spin = std::max(result.spin, spin);
			if (p.allWheelDrive && p.tractionControl)
				assert(spin < 1.51f + .20f * std::fabs(state.patch[w].velocityLong));
		}
	}
	result.acceleration /= samples;
	result.frontTorque /= samples;
	result.rearTorque /= samples;
	result.rpm /= samples;
	return result;
}

static void ContactTransitions(const Parameters& p)
{
	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = 1.f / 75;
	input.integrate = input.drivetrain = input.positivePowerAllowed = input.engineOn = true;
	SetSupport(input, p, 2);
	for (int w = 0; w < kPatchCount; ++w) state.patch[w].wheelOmega = 14;
	for (int frame = 0; frame < 900; ++frame) {
		unsigned mask = frame < 150 ? 15 : frame < 300 ? 12 : frame < 375 ? 0 : 15;
		input.throttle = frame < 450 || frame >= 600 ? 1.f : 0;
		input.brake = frame >= 450 && frame < 600 ? 1.f : 0;
		input.driveDirection = frame < 600 ? 1.f : -1.f;
		state.forward = frame < 450 ? .66f : frame < 600 ? 0 : -.66f;
		state.left = state.yawRate = 0;
		input.loadTargetLong = state.contactAccelerationLong;
		for (int w = 0; w < kPatchCount; ++w) {
			input.hit[w] = input.supported[w] = (mask & (1u << w)) != 0;
			input.support[w] = input.supported[w] ? 1.f : 0;
		}
		assert(StepFrame(state, p, input));
		assert(!state.nanCount && !state.negativeLoadCount && !state.capacityCount);
		if (frame == 449) assert(state.contactAccelerationLong > 15);
		if (frame == 599)
			for (const auto& patch : state.patch) assert(std::fabs(patch.wheelOmega) < .01f);
		if (frame > 750) assert(state.contactAccelerationLong < -15);
	}
}

//a blocked truck with its front tyres on a climbable face hands that face the front drive
static void FaceClimb(const Parameters& p, unsigned mask, float dt)
{
	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = dt;
	input.integrate = input.drivetrain = input.positivePowerAllowed = input.engineOn = true;
	input.throttle = input.driveDirection = 1;
	SetSupport(input, p, 2);
	float capacity = 2 * p.mass * 9.81f * .25f;
	for (int w = 0; w < kPatchCount; ++w) {
		input.hit[w] = input.supported[w] = (mask & (1u << w)) != 0;
		input.support[w] = input.supported[w] ? 1.f : 0;
		input.climbCapacity[w] = w < 2 ? capacity : 0;
	}
	float face = 0, spin = 0;
	for (int frame = 0; frame < int(4 / dt); ++frame) {
		state.forward = state.left = state.yawRate = 0;
		input.loadTargetLong = state.contactAccelerationLong;
		assert(StepFrame(state, p, input));
		assert(!state.nanCount && !state.negativeLoadCount && !state.capacityCount);
		for (int w = 0; w < kPatchCount; ++w)
			assert(std::fabs(state.climbForce[w]) <= state.climbCapacity[w] + .01f && (w < 2 || state.climbForce[w] == 0));
		assert(OmegaToRPM(state.engineOmega) < p.engineMaxRPM * 1.09f);
		if (frame * dt < 2) continue;
		face = std::max(face, std::min(state.climbForce[0], state.climbForce[1]));
		for (int w = 0; w < 2; ++w) spin = std::max(spin, std::fabs(state.patch[w].wheelOmega) * p.wheelRadiusF);
	}
	assert(face > capacity * .8f);
	assert(spin < 5);
	printf("face climb mask %u: front face %.0f of %.0f N, front tread %.2f m/s\n", mask, face, capacity, spin);
}

int main()
{
	using namespace Drivables;
	auto profiles = ReadProfiles("config/NewVegasDrivables.ini");
	auto it = std::find_if(profiles.begin(), profiles.end(), [](const Profile& p) { return p.section == "Vehicle46"; });
	assert(it != profiles.end());
	Config config;
	for (const auto& key : it->value) ApplyKey(config, key.first, key.second, true);
	assert(config.allWheelDrive && config.tractionControl);
	assert(!Config().allWheelDrive && ConfigValueValid("bAllWheelDrive", "1"));
	for (const char* invalid : {"2", "-1", "nan", "1x"}) assert(!ConfigValueValid("bAllWheelDrive", invalid));
	Parameters p = BuildDynamicsParameters(config);
	float rearLock = config.mass * 9.81f * p.frontDistance / (p.frontDistance + p.rearDistance)
		* std::max(config.gripSoft, config.gripHard) * p.wheelRadiusR;
	assert(config.handbrakeLock > 0 && std::fabs(p.handbrakeTorque - config.handbrakeLock * rearLock) < 1);
	assert(BuildDynamicsParameters(Config()).handbrakeTorque == Parameters().handbrakeTorque);
	for (const char* invalid : {"0", "-1", "4", "nan"}) assert(!ConfigValueValid("fHandbrakeLock", invalid));
	printf("handbrake: %.0f Nm, %.2f of the %.0f Nm that locks the rear axle at rest\n", p.handbrakeTorque, config.handbrakeLock, rearLock);
	Parameters before = p;
	before.allWheelDrive = before.tractionControl = false;
	auto old = HoldSpeed(before, .66f, 1, 15, false, 1.f / 75);
	auto fixed = HoldSpeed(p, .66f, 1, 15, false, 1.f / 75);
	assert(old.frontTorque == 0 && old.spin > 10);
	assert(fixed.frontTorque > 5000 && fixed.rearTorque > 10000);
	assert(fixed.spin < old.spin * .15f && fixed.acceleration > old.acceleration);
	assert(fixed.rpm < 3500);
	printf("log-speed replay: excess tread speed %.2f -> %.2f m/s, pull %.2f -> %.2f m/s2, rpm %.0f -> %.0f\n",
		old.spin, fixed.spin, old.acceleration, fixed.acceleration, old.rpm, fixed.rpm);
	unsigned cases = 0;
	for (float dt : {1.f / 30, 1.f / 75, 1.f / 144})
		for (float direction : {-1.f, 1.f})
			for (unsigned mask = 0; mask < 16; ++mask)
				for (bool split : {false, true}) {
					auto r = HoldSpeed(p, .66f * direction, direction, mask, split, dt);
					assert(mask ? r.acceleration > 0 : r.acceleration == 0);
					if (mask == 3 && !split) assert(r.frontTorque > 10000 && r.rearTorque == 0);
					if (mask == 12 && !split) assert(r.rearTorque > 10000 && r.frontTorque == 0);
					++cases;
				}
	for (float speed : {0.f, 5.f, 15.f, 30.f}) HoldSpeed(p, speed, 1, 15, false, 1.f / 75);
	ContactTransitions(p);
	for (unsigned mask : {15u, 12u})
		for (float dt : {1.f / 30, 1.f / 75, 1.f / 144}) FaceClimb(p, mask, dt);
	for (int mode = 0; mode < 3; ++mode) {
		Config incompatible = config;
		if (mode == 0) incompatible.bicycle = true;
		if (mode == 1) incompatible.motorcycle = true;
		if (mode == 2) incompatible.differentialSteering = true;
		assert(!BuildDynamicsParameters(incompatible).allWheelDrive);
	}
	printf("traction: %u forward/reverse, contact-mask, split-grip and frame-rate cases passed\n", cases);
}
