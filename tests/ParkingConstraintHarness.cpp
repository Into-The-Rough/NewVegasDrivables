#define main FleetCalibrationMain
#include "FleetCalibration.cpp"
#undef main
#include <cassert>
#include <cstdio>

static void CheckGrip(const State& state, const Parameters& p)
{
	for (int w = 0; w < kPatchCount; w++) {
		const auto& patch = state.patch[w];
		if (patch.capacity <= 0) continue;
		float longitudinal = patch.forceLong / patch.capacity;
		float lateral = patch.forceLat / (patch.capacity * Clamp(p.lateralGripScale, .5f, 1.5f));
		assert(longitudinal * longitudinal + lateral * lateral < 1.0001f);
	}
}

static void ExternalStep(State& state, const Parameters& p, FrameInput& input)
{
	state.heading = state.positionX = state.positionY = 0;
	input.loadTargetLong = state.contactAccelerationLong;
	input.loadTargetLat = state.contactAccelerationLat;
	assert(StepFrame(state, p, input));
	CheckGrip(state, p);
	float cs = std::cos(state.headingDelta), sn = std::sin(state.headingDelta);
	float forward = state.forward - state.externalForward;
	float left = state.left - state.externalLeft;
	//havok applies gravity after the commanded velocity delta
	state.forward = cs * forward - sn * left + input.externalAccelerationLong * input.dt;
	state.left = sn * forward + cs * left + input.externalAccelerationLat * input.dt;
}

static void Hold(const Parameters& p, int hz, int flats, float longGravity, float lateralGravity, float steering)
{
	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = 1.0f / hz;
	input.drivetrain = input.integrate = input.parkHold = input.engineOn = true;
	input.steering = steering;
	SetSupport(input, p, 1.15f);
	for (int w = 0; w < kPatchCount; w++)
		if (flats & (1 << w)) input.surfaceFriction[w] *= .8f;
	for (int i = 0; i < hz; i++) ExternalStep(state, p, input);
	input.externalAccelerationLong = longGravity;
	input.externalAccelerationLat = lateralGravity;
	input.normalAcceleration = std::sqrt(9.81f * 9.81f - longGravity * longGravity - lateralGravity * lateralGravity);
	float distance = 0;
	for (int i = 0; i < hz * 10; i++) {
		ExternalStep(state, p, input);
		distance += std::hypot(state.forward, state.left) * input.dt;
		if (std::hypot(state.forward, state.left) > .0001f || std::fabs(state.yawRate) > .0001f) {
			std::fprintf(stderr, "hold failed bicycle=%d hz=%d flats=%d slope=%g,%g steer=%g frame=%d speed=%g,%g yaw=%g\n",
				p.bicycle, hz, flats, longGravity, lateralGravity, steering, i, state.forward, state.left, state.yawRate);
			std::abort();
		}
	}
	assert(distance < .001f);
	input.parkHold = false;
	input.throttle = 1;
	input.driveDirection = 1;
	for (int i = 0; i < hz; i++) {
		ExternalStep(state, p, input);
		assert(!state.parkingBrake && state.externalForward == 0 && state.externalLeft == 0);
	}
}

static void Momentum(const Parameters& p)
{
	for (float sign : {-1.0f, 1.0f}) {
		State state;
		Reset(state, p);
		state.parkingBrake = true;
		state.left = sign * .002f;
		state.yawRate = sign * .001f;
		for (int w = 0; w < kPatchCount; w++) {
			state.patch[w].supported = PatchActive(p, w);
			state.patch[w].capacity = 10000;
			state.patch[w].steer = w < 2 ? .3f * sign : 0;
		}
		ApplyParkingConstraint(state, p, .01f);
		assert(std::fabs(state.left + state.sumLeft / p.mass * .01f) < .000001f);
		assert(std::fabs(state.yawRate + state.yawMoment / YawInertia(p) * .01f) < .000001f);
		CheckGrip(state, p);
		state.patch[0].supported = state.patch[1].supported = false;
		ApplyParkingConstraint(state, p, .01f);
		assert(state.parkingLateralForce == 0);
	}
}

static void Limits(const Parameters& p)
{
	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = 1.0f / 60;
	input.drivetrain = input.integrate = input.parkHold = true;
	SetSupport(input, p, .1f);
	input.externalAccelerationLat = 7;
	input.normalAcceleration = 7;
	for (int i = 0; i < 60; i++) ExternalStep(state, p, input);
	assert(state.left > 1);
	state.left = 2;
	state.yawRate = .5f;
	ExternalStep(state, p, input);
	assert(state.externalForward == 0 && state.externalLeft == 0 && state.parkingLateralForce == 0);
	for (int w = 0; w < kPatchCount; w++) input.supported[w] = input.hit[w] = false;
	for (int i = 0; i < 120; i++) ExternalStep(state, p, input);
	assert(state.sumLoad == 0 && state.parkingForce == 0 && state.parkingLateralForce == 0);
	assert(state.externalForward == 0 && state.externalLeft == 0);
	state.externalForward = state.externalLeft = 10;
	input.dt = 0;
	assert(StepFrame(state, p, input));
	assert(state.externalForward == 0 && state.externalLeft == 0);
}

int main()
{
	auto profiles = ReadProfiles("config/NewVegasDrivables.ini");
	auto bike = std::find_if(profiles.begin(), profiles.end(), [](const Profile& p) { return p.section == "Vehicle4"; });
	assert(bike != profiles.end());
	Parameters motorcycle = BuildParameters(*bike), car;
	for (auto p : {motorcycle, car}) {
		for (int hz : {30, 60, 75, 120})
			for (int flats : {0, 1, 4, 5})
				for (float along : {-1.0f, 0.0f, 1.0f})
					for (float across : {-2.5f, 0.0f, 2.5f})
						for (float steering : {-.25f, 0.0f, .25f}) Hold(p, hz, flats, along, across, steering);
		Limits(p);
		Momentum(p);
	}
	std::puts("parking: 864 slope/flat/rate/steering cases, throttle release, sliding, airborne and reset passed");
}
