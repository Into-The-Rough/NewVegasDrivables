#include "../dynamics/DynamicsCore.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

using namespace DrivingDynamics;

struct Result
{
	float forward = 0;
	float left = 0;
	float yaw = 0;
	float heading = 0;
	float distance = 0;
	float lateralDistance = 0;
	float energy = 0;
	float minLoad = 1e9f;
	float maxLoadError = 0;
	float maxUtil = 0;
	std::uint32_t bad = 0;
};

enum Scenario
{
	kLaunch,
	kBrake,
	kTurnLeft,
	kTurnRight,
	kCombined,
	kAirborne
};

static void SetSupport(FrameInput& input, bool supported)
{
	for (int w = 0; w < kPatchCount; w++) {
		input.hit[w] = supported;
		input.supported[w] = supported;
		input.support[w] = supported ? 1.0f : 0;
		input.freeRolling[w] = true;
		input.longitudinalEnabled[w] = false;
	}
}

static Result Run(Scenario scenario, int hz, const Parameters* supplied = nullptr)
{
	Parameters p;
	if (supplied) p = *supplied;
	State state;
	Reset(state, p);
	FrameInput input;
	input.prescribedLongitudinal = true;
	input.integrate = true;
	SetSupport(input, true);
	float duration = 6.0f;
	if (scenario == kBrake) state.forward = 20.0f;
	else if (scenario == kTurnLeft || scenario == kTurnRight || scenario == kCombined)
		state.forward = 15.0f;
	else if (scenario == kAirborne) {
		state.forward = 15.0f;
		state.left = 2.0f;
		state.yawRate = 0.4f;
		duration = 2.0f;
		SetSupport(input, false);
	}
	Result result;
	float lastAccelLong = 0;
	float lastAccelLat = 0;
	float time = 0;
	float frame = 1.0f / hz;
	while (time < duration - 0.000001f) {
		input.dt = duration - time < frame ? duration - time : frame;
		input.steering = 0;
		input.positivePowerAllowed = false;
		std::memset(input.longitudinalRequest, 0, sizeof(input.longitudinalRequest));
		std::memset(input.longitudinalEnabled, 0, sizeof(input.longitudinalEnabled));
		if (scenario == kLaunch && time < 4.0f) {
			input.longitudinalRequest[2] = input.longitudinalRequest[3] = 4500.0f;
			input.longitudinalEnabled[2] = input.longitudinalEnabled[3] = true;
			input.positivePowerAllowed = true;
		}
		else if (scenario == kBrake && state.forward > 0.1f) {
			input.longitudinalRequest[0] = input.longitudinalRequest[1] = -5000.0f;
			input.longitudinalRequest[2] = input.longitudinalRequest[3] = -3000.0f;
			for (int w = 0; w < kPatchCount; w++) input.longitudinalEnabled[w] = true;
		}
		else if (scenario == kTurnLeft) input.steering = 0.16f;
		else if (scenario == kTurnRight) input.steering = -0.16f;
		else if (scenario == kCombined) {
			input.steering = 0.18f;
			input.longitudinalRequest[2] = input.longitudinalRequest[3] = 4500.0f;
			input.longitudinalEnabled[2] = input.longitudinalEnabled[3] = true;
			input.positivePowerAllowed = true;
		}
		input.loadTargetLong = lastAccelLong;
		input.loadTargetLat = lastAccelLat;
		if (!StepFrame(state, p, input)) result.bad++;
		lastAccelLong = state.contactAccelerationLong;
		lastAccelLat = state.contactAccelerationLat;
		for (int w = 0; w < kPatchCount; w++) {
			if (state.patch[w].normalLoad < result.minLoad)
				result.minLoad = state.patch[w].normalLoad;
			if (state.patch[w].utilization > result.maxUtil)
				result.maxUtil = state.patch[w].utilization;
		}
		float loadError = std::fabs(state.sumLoad
			- (scenario == kAirborne ? 0.0f : p.mass * 9.81f));
		if (loadError > result.maxLoadError) result.maxLoadError = loadError;
		time += input.dt;
	}
	result.forward = state.forward;
	result.left = state.left;
	result.yaw = state.yawRate;
	result.heading = state.heading;
	result.distance = state.positionX;
	result.lateralDistance = state.positionY;
	result.energy = 0.5f * p.mass * (state.forward * state.forward + state.left * state.left)
		+ 0.5f * YawInertia(p) * state.yawRate * state.yawRate;
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.powerCount + state.lateralSignCount;
	return result;
}

static float Relative(float value, float reference)
{
	float scale = std::fabs(reference);
	if (scale < 0.01f) scale = 0.01f;
	return std::fabs(value - reference) / scale;
}

static bool Near(float value, float reference, float tolerance)
{
	return Relative(value, reference) <= tolerance;
}

static float Path(const Result& result)
{
	return std::sqrt(result.distance * result.distance
		+ result.lateralDistance * result.lateralDistance);
}

static bool Valid(const Result& result)
{
	return result.minLoad >= -0.001f
		&& result.maxLoadError < 0.5f
		&& result.maxUtil <= 1.0001f
		&& result.bad == 0;
}

static bool Matches(Scenario scenario, const Result& result, const Result& reference)
{
	if (!Valid(result)) return false;
	if (scenario == kLaunch)
		return Near(result.forward, reference.forward, 0.02f)
			&& std::fabs(result.left) < 0.001f
			&& std::fabs(result.yaw) < 0.001f
			&& Near(result.distance, reference.distance, 0.02f);
	if (scenario == kBrake)
		return std::fabs(result.forward) < 0.12f
			&& std::fabs(result.left) < 0.001f
			&& std::fabs(result.yaw) < 0.001f
			&& Near(result.distance, reference.distance, 0.02f);
	if (scenario == kAirborne)
		return Near(result.forward, reference.forward, 0.002f)
			&& Near(result.left, reference.left, 0.002f)
			&& Near(result.yaw, reference.yaw, 0.002f)
			&& Near(result.distance, reference.distance, 0.002f)
			&& Near(result.lateralDistance, reference.lateralDistance, 0.002f)
			&& Near(result.energy, reference.energy, 0.002f);
	return Near(result.forward, reference.forward, 0.03f)
		&& Near(result.left, reference.left, 0.03f)
		&& Near(result.yaw, reference.yaw, 0.03f)
		&& Near(result.heading, reference.heading, 0.03f)
		&& Near(Path(result), Path(reference), 0.03f);
}

static const char* Name(Scenario scenario)
{
	switch (scenario) {
		case kLaunch: return "launch";
		case kBrake: return "brake";
		case kTurnLeft: return "turn";
		case kCombined: return "combined";
		case kAirborne: return "airborne";
		default: return "mirror";
	}
}

static bool ContactGate()
{
	Parameters p;
	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.loadTargetLong = 3.0f;
	input.loadTargetLat = 4.0f;
	input.prescribedLongitudinal = true;
	for (int w = 0; w < kPatchCount; w++) {
		input.hit[w] = input.supported[w] = true;
		input.support[w] = 1.0f;
		input.freeRolling[w] = true;
	}
	for (int frame = 0; frame < 75; frame++)
		if (!StepFrame(state, p, input)) return false;
	float frontLoad = state.patch[0].normalLoad + state.patch[1].normalLoad;
	float rearLoad = state.patch[2].normalLoad + state.patch[3].normalLoad;
	float leftLoad = state.patch[0].normalLoad + state.patch[2].normalLoad;
	float rightLoad = state.patch[1].normalLoad + state.patch[3].normalLoad;
	bool transfer = rearLoad > frontLoad && rightLoad > leftLoad;
	float fullLoad[kPatchCount];
	for (int w = 0; w < kPatchCount; w++) fullLoad[w] = state.patch[w].normalLoad;
	auto loadNear = [](float value, float reference) {
		return std::fabs(value - reference) < 0.5f;
	};
	input.loadTargetLong = state.loadAccelLong;
	input.loadTargetLat = state.loadAccelLat;
	input.support[2] = input.support[3] = 0.5f;
	if (!StepFrame(state, p, input)) return false;
	bool transition = loadNear(state.patch[0].normalLoad, fullLoad[0])
		&& loadNear(state.patch[1].normalLoad, fullLoad[1])
		&& loadNear(state.patch[2].normalLoad, fullLoad[2] * 0.5f)
		&& loadNear(state.patch[3].normalLoad, fullLoad[3] * 0.5f)
		&& state.sumLoad < p.mass * 9.81f;
	input.supported[2] = input.supported[3] = false;
	input.support[2] = input.support[3] = 0;
	if (!StepFrame(state, p, input)) return false;
	bool partial = state.patch[2].normalLoad == 0 && state.patch[3].normalLoad == 0
		&& loadNear(state.patch[0].normalLoad, fullLoad[0])
		&& loadNear(state.patch[1].normalLoad, fullLoad[1])
		&& state.sumLoad < p.mass * 9.81f;
	for (int w = 0; w < kPatchCount; w++) {
		input.supported[w] = false;
		input.support[w] = 0;
	}
	if (!StepFrame(state, p, input)) return false;
	bool airborne = state.sumLoad == 0 && state.sumForward == 0
		&& state.sumLeft == 0 && state.yawMoment == 0;
	std::printf("contact        transfer %s transition %s partial %s airborne %s\n",
		transfer ? "PASS" : "FAIL", transition ? "PASS" : "FAIL", partial ? "PASS" : "FAIL",
		airborne ? "PASS" : "FAIL");
	return transfer && transition && partial && airborne;
}

static bool PartialContactLoadCouplingGate()
{
	Parameters p;
	p.mass = 1500.0f;
	p.conservePartialTireLoad = true;
	auto MakeInput = []() {
		FrameInput input;
		input.dt = 1.0f / 75.0f;
		input.normalAcceleration = 9.81f;
		input.suspensionLoadMeasured = true;
		input.prescribedLongitudinal = true;
		for (int w = 0; w < kPatchCount; w++) {
			input.hit[w] = true;
			input.freeRolling[w] = true;
			input.surfaceFriction[w] = 1.0f;
		}
		return input;
	};
	auto ResidualsZero = [](const State& state) {
		return Near(state.partialLoadForceResidual, 0, 0.001f)
			&& Near(state.partialLoadRollResidual, 0, 0.001f)
			&& Near(state.partialLoadPitchResidual, 0, 0.001f);
	};

	FrameInput input = MakeInput();
	const float recordedLoad[4] = { 0, 3912.0f, 1917.0f, 7106.0f };
	for (int w = 0; w < kPatchCount; w++) {
		input.supported[w] = w != 0;
		input.support[w] = w != 0 ? 1.0f : 0;
		input.suspensionLoad[w] = recordedLoad[w];
	}
	State recorded;
	Reset(recorded, p);
	if (!StepFrame(recorded, p, input)) return false;
	bool recordedFrame = Near(recorded.sumLoad, 12935.0f, 0.5f)
		&& recorded.patch[0].normalLoad == 0
		&& Near(recorded.patch[1].normalLoad, recordedLoad[1], 0.5f)
		&& Near(recorded.patch[2].normalLoad, recordedLoad[2], 0.5f)
		&& Near(recorded.patch[3].normalLoad, recordedLoad[3], 0.5f)
		&& recorded.partialLoadMeasured && recorded.partialLoadCoupled
		&& recorded.partialLoadMask == 0xE && ResidualsZero(recorded);

	input = MakeInput();
	input.supported[2] = true;
	input.support[2] = 1.0f;
	input.suspensionLoad[2] = 89.0f;
	State single;
	Reset(single, p);
	if (!StepFrame(single, p, input)) return false;
	bool singleCorner = Near(single.sumLoad, 89.0f, 0.1f)
		&& Near(single.patch[2].normalLoad, 89.0f, 0.1f)
		&& single.patch[0].normalLoad == 0 && single.patch[1].normalLoad == 0
		&& single.patch[3].normalLoad == 0 && single.partialLoadMask == 0x4
		&& single.partialLoadCoupled && ResidualsZero(single);

	input = MakeInput();
	input.supported[0] = input.supported[1] = true;
	input.support[0] = input.support[1] = 1.0f;
	input.suspensionLoad[0] = 3437.0f;
	input.suspensionLoad[1] = 2067.0f;
	State terminal;
	Reset(terminal, p);
	if (!StepFrame(terminal, p, input)) return false;
	bool terminalFrame = Near(terminal.sumLoad, 5504.0f, 0.5f)
		&& Near(terminal.patch[0].normalLoad, 3437.0f, 0.5f)
		&& Near(terminal.patch[1].normalLoad, 2067.0f, 0.5f)
		&& terminal.patch[2].normalLoad == 0 && terminal.patch[3].normalLoad == 0
		&& terminal.partialLoadMask == 0x3 && terminal.partialLoadScale < 1.0f;

	input = MakeInput();
	State reacquire;
	Reset(reacquire, p);
	if (!StepFrame(reacquire, p, input)) return false;
	input.supported[0] = true;
	input.support[0] = 1.0f;
	input.suspensionLoad[0] = 4000.0f;
	if (!StepFrame(reacquire, p, input)) return false;
	bool rise = reacquire.patch[0].support > 0 && reacquire.patch[0].support < 1.0f
		&& Near(reacquire.patch[0].normalLoad,
			4000.0f * reacquire.patch[0].support, 0.5f)
		&& Near(reacquire.partialLoadSource, 4000.0f, 0.5f)
		&& reacquire.partialLoadTarget < reacquire.partialLoadSource
		&& reacquire.partialLoadCoupled;

	input = MakeInput();
	input.supported[0] = true;
	input.support[0] = 1.0f;
	input.suspensionLoad[0] = std::nanf("");
	State invalid;
	Reset(invalid, p);
	if (!StepFrame(invalid, p, input)) return false;
	bool failClosed = invalid.sumLoad > 1000.0f
		&& !invalid.partialLoadMeasured && !invalid.partialLoadCoupled
		&& invalid.partialLoadMask == 0;

	input = MakeInput();
	State airborne;
	Reset(airborne, p);
	if (!StepFrame(airborne, p, input)) return false;
	bool allAir = airborne.sumLoad == 0 && airborne.partialLoadTarget == 0
		&& !airborne.partialLoadCoupled && airborne.partialLoadMask == 0;

	Parameters optOutParameters = p;
	optOutParameters.conservePartialTireLoad = false;
	input = MakeInput();
	input.supported[0] = true;
	input.support[0] = 1.0f;
	input.suspensionLoad[0] = 89.0f;
	State optOut;
	Reset(optOut, optOutParameters);
	if (!StepFrame(optOut, optOutParameters, input)) return false;
	bool gated = optOut.sumLoad > 1000.0f && !Near(optOut.sumLoad, 89.0f, 0.5f)
		&& !optOut.partialLoadCoupled && optOut.partialLoadTarget == 0;

	bool pass = recordedFrame && singleCorner && terminalFrame && rise
		&& failClosed && allAir && gated;
	std::printf("partial load   recorded %.0f single %.0f terminal %.0f rise %.0f/%.0f invalid %.0f air %.0f optout %.0f %s\n",
		recorded.sumLoad, single.sumLoad, terminal.sumLoad,
		reacquire.partialLoadTarget, reacquire.partialLoadSource,
		invalid.sumLoad, airborne.sumLoad, optOut.sumLoad,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool ContactReleaseGraceGate()
{
	const int rates[] = { 30, 60, 75, 120 };
	const int expected[] = { 1, 2, 3, 5 };
	bool ratesPass = true;
	for (int r = 0; r < 4; r++) {
		ContactReleaseGrace grace;
		float step = 1.0f / rates[r];
		AdvanceContactReleaseGrace(grace, true, true, false, step, 0.045f);
		int masked = 0;
		while (AdvanceContactReleaseGrace(grace, false, true, false, step, 0.045f))
			masked++;
		if (masked != expected[r] || grace.remaining != 0) ratesPass = false;
	}
	ContactReleaseGrace rearm;
	AdvanceContactReleaseGrace(rearm, true, true, false, 0.02f, 0.045f);
	bool firstMiss = AdvanceContactReleaseGrace(rearm, false, true, false, 0.02f, 0.045f);
	AdvanceContactReleaseGrace(rearm, true, true, false, 0.02f, 0.045f);
	bool resetMiss = AdvanceContactReleaseGrace(rearm, false, true, false, 0.02f, 0.045f);
	bool frontRelease = !AdvanceContactReleaseGrace(rearm, false, false, false, 0.01f, 0.045f)
		&& rearm.remaining == 0;
	AdvanceContactReleaseGrace(rearm, true, true, false, 0.01f, 0.045f);
	bool inhibited = !AdvanceContactReleaseGrace(rearm, false, true, true, 0.01f, 0.045f)
		&& rearm.remaining == 0;
	bool unarmed = AdvanceContactReleaseGrace(rearm, true, false, false, 0.01f, 0.045f)
		&& rearm.remaining == 0
		&& !AdvanceContactReleaseGrace(rearm, false, true, false, 0.01f, 0.045f);
	bool pass = ratesPass && firstMiss && resetMiss && frontRelease && inhibited && unarmed;
	std::printf("contact grace rates %u rearm %u/%u front %u inhibited %u unarmed %u %s\n",
		ratesPass ? 1 : 0, firstMiss ? 1 : 0, resetMiss ? 1 : 0,
		frontRelease ? 1 : 0, inhibited ? 1 : 0, unarmed ? 1 : 0,
		pass ? "PASS" : "FAIL");
	return pass;
}

struct DriveResult
{
	float forward = 0;
	float distance = 0;
	float rpm = 0;
	float maxRPM = 0;
	float limiterTime = 0;
	float maxSlip = 0;
	float maxUtil = 0;
	float minClutch = 1;
	float maxAccelStep = 0;
	float maxEnergyGain = 0;
	float maxCoupledSlipRPM = 0;
	float lastAcceleration = 0;
	std::uint32_t gear = 1;
	std::uint32_t maxGear = 1;
	std::int32_t direction = 1;
	std::uint32_t shifts = 0;
	std::uint32_t clutchChatter = 0;
	std::uint32_t bad = 0;
	bool monotonic = true;
};

enum DriveScenario
{
	kDriveLaunch,
	kDriveCoast,
	kDriveBrake,
	kDriveBurnout,
	kDriveHandbrake,
	kDriveGrade,
	kDriveBoost,
	kDriveReverse,
	kDriveRollback,
	kDriveDirectionChange,
	kDriveShiftHunt,
	kDriveTop
};

static float MechanicalEnergy(const State& state, const Parameters& p)
{
	float energy = 0.5f * p.mass
		* (state.forward * state.forward + state.left * state.left)
		+ 0.5f * YawInertia(p) * state.yawRate * state.yawRate
		+ 0.5f * p.engineInertia * state.engineOmega * state.engineOmega;
	for (int w = 0; w < kPatchCount; w++) {
		float inertia = w < 2 ? p.wheelInertiaF : p.wheelInertiaR;
		energy += 0.5f * inertia * state.patch[w].wheelOmega * state.patch[w].wheelOmega;
	}
	return energy;
}

static void SeedSpeed(State& state, const Parameters& p, float speed,
	std::uint32_t gear)
{
	state.forward = speed;
	state.gear = gear;
	state.pendingGear = gear;
	state.clutch = 1.0f;
	for (int w = 0; w < kPatchCount; w++) {
		float radius = w < 2 ? p.wheelRadiusF : p.wheelRadiusR;
		state.patch[w].wheelOmega = speed / radius;
	}
	float ratio = TransmissionRatio(state, p);
	state.engineOmega = std::fabs(state.patch[2].wheelOmega * ratio);
}

static DriveResult RunDrive(DriveScenario scenario, int hz, float diffLock = 0.68f,
	bool unloadRearRight = false, std::uint32_t seedGear = 3,
	const Parameters* supplied = nullptr)
{
	Parameters p;
	if (supplied) p = *supplied;
	else {
		p.differentialLock = diffLock;
		p.engineTorque = 213.0f;
		p.clutchCapacity = p.engineTorque * 1.65f;
	}
	State state;
	Reset(state, p);
	FrameInput input;
	input.drivetrain = true;
	input.integrate = true;
	input.engineOn = true;
	SetSupport(input, true);
	if (unloadRearRight) {
		input.supported[3] = false;
		input.support[3] = 0;
	}
	float duration = 8.0f;
	if (scenario == kDriveCoast || scenario == kDriveBrake
		|| scenario == kDriveHandbrake) {
		SeedSpeed(state, p, 20.0f, seedGear);
		input.engineOn = false;
		duration = scenario == kDriveBrake ? 5.0f
			: (scenario == kDriveHandbrake ? 3.0f : 6.0f);
	}
	else if (scenario == kDriveGrade || scenario == kDriveBoost) {
		SeedSpeed(state, p, 10.0f, 1);
		if (scenario == kDriveBoost) duration = 8.0f;
	}
	else if (scenario == kDriveRollback) {
		SeedSpeed(state, p, -4.0f, 1);
		state.engineOmega = RPMToOmega(p.engineIdleRPM);
		duration = 6.0f;
	}
	else if (scenario == kDriveDirectionChange) {
		state.direction = -1;
		SeedSpeed(state, p, -4.0f, 1);
		duration = 6.0f;
	}
	else if (scenario == kDriveShiftHunt) {
		SeedSpeed(state, p, 9.0f, 2);
		state.engineOmega = RPMToOmega(p.engineMaxRPM);
		state.patch[2].wheelOmega = state.patch[3].wheelOmega = 13.7f / p.wheelRadiusR;
		duration = 0.75f;
	}
	else if (scenario == kDriveTop) duration = 30.0f;
	DriveResult result;
	result.maxGear = state.gear;
	float time = 0;
	float frame = 1.0f / hz;
	float priorSpeed = std::fabs(state.forward);
	float priorEnergy = MechanicalEnergy(state, p);
	std::uint32_t priorGear = state.gear;
	while (time < duration - 0.000001f) {
		input.dt = duration - time < frame ? duration - time : frame;
		input.throttle = 0;
		input.brake = 0;
		input.handbrake = 0;
		input.boost = false;
		input.driveDirection = 0;
		input.gradeAcceleration = 0;
		input.normalAcceleration = 9.81f;
		if (scenario == kDriveLaunch || scenario == kDriveTop) {
			input.throttle = 1;
			input.driveDirection = 1;
		}
		else if (scenario == kDriveBrake) input.brake = 1;
		else if (scenario == kDriveBurnout) {
			input.throttle = input.brake = 1;
			input.driveDirection = 1;
		}
		else if (scenario == kDriveHandbrake) input.handbrake = 1;
		else if (scenario == kDriveGrade || scenario == kDriveBoost
			|| scenario == kDriveShiftHunt) {
			input.throttle = 1;
			input.driveDirection = 1;
			float pitch = scenario == kDriveShiftHunt ? 0.30f : 0.45f;
			input.gradeAcceleration = RoadPitchGradeAcceleration(pitch);
			input.normalAcceleration = 9.81f * std::cos(pitch);
			input.boost = scenario == kDriveBoost || scenario == kDriveShiftHunt;
		}
		else if (scenario == kDriveReverse) {
			input.throttle = 1;
			input.driveDirection = -1;
		}
		else if (scenario == kDriveRollback || scenario == kDriveDirectionChange) {
			input.throttle = 1;
			input.driveDirection = 1;
			if (scenario == kDriveRollback) {
				input.gradeAcceleration = RoadPitchGradeAcceleration(0.22f);
				input.normalAcceleration = 9.81f * std::cos(0.22f);
			}
		}
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		float rpm = OmegaToRPM(state.engineOmega);
		if (rpm > result.maxRPM) result.maxRPM = rpm;
		if (state.limiterActive) result.limiterTime += input.dt;
		float accelStep = std::fabs(state.accelerationLong - result.lastAcceleration);
		if (accelStep > result.maxAccelStep) result.maxAccelStep = accelStep;
		result.lastAcceleration = state.accelerationLong;
		float slipL = std::fabs(state.patch[2].slipRatio);
		float slipR = std::fabs(state.patch[3].slipRatio);
		float slip = slipL > slipR ? slipL : slipR;
		if (slip > result.maxSlip) result.maxSlip = slip;
		for (int w = 0; w < kPatchCount; w++)
			if (state.patch[w].utilization > result.maxUtil)
				result.maxUtil = state.patch[w].utilization;
		if (state.clutch < result.minClutch) result.minClutch = state.clutch;
		if (state.clutch > 0.95f && state.shiftTimer <= 0
			&& input.brake == 0 && input.handbrake == 0) {
			float slipRPM = std::fabs(state.clutchSlipRPM);
			if (slipRPM > result.maxCoupledSlipRPM)
				result.maxCoupledSlipRPM = slipRPM;
		}
		if (state.gear != priorGear) {
			result.shifts++;
			priorGear = state.gear;
		}
		if (state.gear > result.maxGear) result.maxGear = state.gear;
		float speed = std::fabs(state.forward);
		if ((scenario == kDriveCoast || scenario == kDriveBrake
			|| scenario == kDriveHandbrake) && priorSpeed > 0.10f
			&& speed > priorSpeed + 0.02f)
			result.monotonic = false;
		priorSpeed = speed;
		float energy = MechanicalEnergy(state, p);
		float gain = energy - priorEnergy;
		if (gain > result.maxEnergyGain) result.maxEnergyGain = gain;
		priorEnergy = energy;
		time += input.dt;
	}
	result.forward = state.forward;
	result.distance = state.positionX;
	result.rpm = OmegaToRPM(state.engineOmega);
	result.gear = state.gear;
	result.direction = state.direction;
	result.clutchChatter = state.clutchChatterCount;
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.powerCount + state.lateralSignCount;
	return result;
}

static bool DrivetrainRates()
{
	const int rates[] = { 30, 60, 75, 120 };
	const DriveScenario scenarios[] = {
		kDriveLaunch, kDriveCoast, kDriveBrake, kDriveBurnout,
		kDriveHandbrake, kDriveGrade, kDriveBoost, kDriveReverse,
		kDriveRollback, kDriveDirectionChange, kDriveShiftHunt, kDriveTop
	};
	const char* names[] = {
		"drive", "coast", "stop", "burnout", "handbrk",
		"grade", "boost", "reverse", "rollback", "dirswap", "shifthnt", "top"
	};
	bool pass = true;
	for (DriveScenario scenario : scenarios) {
		DriveResult reference = RunDrive(scenario, 120);
		for (int rate : rates) {
			DriveResult result = RunDrive(scenario, rate);
			bool speedClose = scenario == kDriveBurnout
				? std::fabs(result.forward - reference.forward) < 0.06f
				: Near(result.forward, reference.forward,
					scenario == kDriveBoost ? 0.05f : 0.04f);
			bool ok = result.bad == 0 && result.clutchChatter == 0
				&& result.maxUtil <= 1.0001f
				&& speedClose
				&& Near(result.distance, reference.distance, 0.04f)
				&& (scenario == kDriveBoost || scenario == kDriveHandbrake
					|| result.gear == reference.gear)
				&& result.direction == reference.direction;
			if (scenario != kDriveBrake && scenario != kDriveHandbrake)
				ok = ok && (scenario == kDriveBurnout
					? std::fabs(result.rpm - reference.rpm) < 20.0f
					: Near(result.rpm, reference.rpm, 0.05f));
			if (scenario == kDriveCoast || scenario == kDriveBrake
				|| scenario == kDriveHandbrake)
				ok = ok && result.monotonic && result.maxEnergyGain < 250.0f;
			std::printf("%-8s %3dHz u %7.3f x %8.3f rpm %6.0f g%u slip %.3f cl %.2f cs %.0f chat %u da %.2f E+ %.1f bad %u %s\n",
				names[scenario], rate, result.forward, result.distance, result.rpm,
				result.gear, result.maxSlip, result.minClutch,
				result.maxCoupledSlipRPM, result.clutchChatter,
				result.maxAccelStep, result.maxEnergyGain, result.bad,
				ok ? "PASS" : "FAIL");
			if (!ok) pass = false;
		}
	}
	DriveResult launch = RunDrive(kDriveLaunch, 75);
	DriveResult coast = RunDrive(kDriveCoast, 75);
	DriveResult stop = RunDrive(kDriveBrake, 75);
	DriveResult burnout = RunDrive(kDriveBurnout, 75);
	DriveResult handbrake = RunDrive(kDriveHandbrake, 75);
	DriveResult grade = RunDrive(kDriveGrade, 75);
	DriveResult boost = RunDrive(kDriveBoost, 75);
	DriveResult reverse = RunDrive(kDriveReverse, 75);
	DriveResult rollback = RunDrive(kDriveRollback, 75);
	DriveResult directionChange = RunDrive(kDriveDirectionChange, 75);
	DriveResult shiftHunt = RunDrive(kDriveShiftHunt, 75);
	DriveResult top = RunDrive(kDriveTop, 75);
	bool behavior = launch.shifts > 0 && launch.minClutch < 0.25f
		&& launch.maxAccelStep < 8.0f
		&& coast.forward < 20.0f && coast.monotonic
		&& std::fabs(stop.forward) < 0.15f && stop.monotonic
		&& burnout.maxSlip > 0.20f && burnout.forward < launch.forward * 0.7f
		&& handbrake.maxSlip > 0.20f && handbrake.forward < coast.forward
		&& NetEngineTorque(Parameters(), 3000.0f, 1.0f, true)
			> NetEngineTorque(Parameters(), 3000.0f, 1.0f, false) * 1.40f
		&& boost.maxSlip > grade.maxSlip
		&& reverse.forward < -1.0f && reverse.maxCoupledSlipRPM < 150.0f
		&& reverse.clutchChatter == 0
		&& rollback.forward > 2.0f && rollback.direction == 1
		&& directionChange.forward > 1.0f && directionChange.direction == 1
		&& shiftHunt.maxGear == 2 && shiftHunt.shifts <= 1
		&& std::fabs(top.lastAcceleration) < 0.20f;
	std::printf("drive gates    shift %u/cl%.2f coast %.2f stop %.2f burnout %.2f/%.2f hb %.2f/%.2f grade %.2f boost %.2f reverse %.2f/cs%.0f/chat%u rollback %.2f dirs %.2f/%d hunt g%u/s%u topA %.2f %s\n",
		launch.shifts, launch.minClutch, coast.forward, stop.forward,
		burnout.maxSlip, burnout.forward, handbrake.maxSlip, handbrake.forward,
		grade.forward, boost.forward, reverse.forward,
		reverse.maxCoupledSlipRPM, reverse.clutchChatter, rollback.forward,
		directionChange.forward, directionChange.direction,
		shiftHunt.maxGear, shiftHunt.shifts, top.lastAcceleration,
		behavior ? "PASS" : "FAIL");
	return pass && behavior;
}

static bool DifferentialGate()
{
	DriveResult open = RunDrive(kDriveLaunch, 75, 0, true);
	DriveResult locked = RunDrive(kDriveLaunch, 75, 0.85f, true);
	bool pass = locked.distance > open.distance * 1.08f
		&& locked.maxUtil <= 1.0001f && locked.bad == 0;
	std::printf("differential   open %.2f locked %.2f slip %.2f/%.2f %s\n",
		open.distance, locked.distance, open.maxSlip, locked.maxSlip,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool EngineBrakeGate()
{
	DriveResult first = RunDrive(kDriveCoast, 75, 0.68f, false, 1);
	DriveResult top = RunDrive(kDriveCoast, 75, 0.68f, false, 3);
	bool pass = first.forward < top.forward - 0.25f
		&& first.monotonic && top.monotonic;
	std::printf("engine brake   first %.2f top %.2f %s\n",
		first.forward, top.forward, pass ? "PASS" : "FAIL");
	return pass;
}

static Parameters HotrodProfile(bool measured)
{
	Parameters p;
	p.mass = 1500.0f;
	p.frontDistance = (measured ? 106.18f : 120.0f) / 70.0f;
	p.rearDistance = (measured ? 72.18f : 90.0f) / 70.0f;
	p.halfTrack = (measured ? 62.0f : 70.0f) / 70.0f;
	p.cgHeight = 42.0f / 70.0f;
	p.inertiaScale = 1.45f;
	p.wheelRadiusF = p.wheelRadiusR = 28.5f / 70.0f;
	p.loadSensitivity = 0.82f;
	p.gearCount = 3;
	float topSpeed = 1862.0f / 70.0f;
	float reverseSpeed = 450.0f / 70.0f;
	float maxOmega = RPMToOmega(p.engineMaxRPM);
	float topCombined = maxOmega * p.wheelRadiusR / topSpeed;
	p.gearRatio[0] = topCombined * 3.0f / p.finalDrive;
	p.gearRatio[1] = topCombined * 1.95f / p.finalDrive;
	p.gearRatio[2] = topCombined / p.finalDrive;
	p.reverseRatio = maxOmega * p.wheelRadiusR / reverseSpeed / p.finalDrive;
	p.engineTorque = 213.0f;
	p.engineInertia = 0.32f + p.engineTorque * 0.0002f;
	p.boostTorque = 0.50f / 0.33f;
	p.clutchCapacity = p.engineTorque * 1.65f;
	p.clutchEngage = 5.0f;
	p.brakeTorque = 5692.0f;
	p.differentialLock = 0.68f;
	p.friction = 0.90f;
	float equilibriumOmega = RPMToOmega(p.engineMaxRPM * 0.92f);
	float equilibriumTorque = p.engineTorque * TorqueCurve(p, equilibriumOmega);
	float wheelForce = equilibriumTorque * topCombined * p.drivelineEfficiency
		/ p.wheelRadiusR;
	p.aeroDrag = (wheelForce - p.rollingResistance * p.mass * 9.81f)
		/ (topSpeed * topSpeed);
	return p;
}

static bool HotrodGradeGate()
{
	Parameters p = HotrodProfile(true);
	DriveResult grade = RunDrive(kDriveGrade, 75, 0.68f, false, 3, &p);
	DriveResult boost = RunDrive(kDriveBoost, 75, 0.68f, false, 3, &p);
	bool pass = grade.forward > 9.0f && boost.forward > grade.forward + 1.0f
		&& grade.maxCoupledSlipRPM < 20.0f
		&& boost.maxCoupledSlipRPM < 20.0f
		&& grade.maxGear <= 2 && boost.maxGear <= 2
		&& grade.clutchChatter == 0 && boost.clutchChatter == 0
		&& grade.bad == 0 && boost.bad == 0;
	std::printf("hotrod grade   normal %.2f boost %.2f gear %u/%u sliprpm %.0f/%.0f chat %u/%u %s\n",
		grade.forward, boost.forward, grade.maxGear, boost.maxGear,
		grade.maxCoupledSlipRPM, boost.maxCoupledSlipRPM,
		grade.clutchChatter, boost.clutchChatter,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool HotrodProfileGate()
{
	Parameters old = HotrodProfile(false);
	Parameters p = HotrodProfile(true);
	DriveResult oldLaunch = RunDrive(kDriveLaunch, 75, 0.68f, false, 3, &old);
	DriveResult launch = RunDrive(kDriveLaunch, 75, 0.68f, false, 3, &p);
	DriveResult oldGrade = RunDrive(kDriveGrade, 75, 0.68f, false, 3, &old);
	DriveResult grade = RunDrive(kDriveGrade, 75, 0.68f, false, 3, &p);
	DriveResult boost = RunDrive(kDriveBoost, 75, 0.68f, false, 3, &p);
	DriveResult reverse = RunDrive(kDriveReverse, 75, 0.68f, false, 3, &p);
	Result oldTurn = Run(kTurnLeft, 75, &old);
	Result turn = Run(kTurnLeft, 75, &p);
	Result mirror = Run(kTurnRight, 75, &p);

	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.prescribedLongitudinal = true;
	SetSupport(input, true);
	bool stepped = StepFrame(state, p, input);
	float frontLoad = state.patch[0].normalLoad + state.patch[1].normalLoad;
	float frontShare = frontLoad / state.sumLoad;
	float expectedFrontShare = p.rearDistance / (p.frontDistance + p.rearDistance);
	bool rates = true;
	const int testRates[] = { 30, 60, 120 };
	for (int rate : testRates) {
		DriveResult rateGrade = RunDrive(kDriveGrade, rate, 0.68f, false, 3, &p);
		Result rateTurn = Run(kTurnLeft, rate, &p);
		rates = rates && rateGrade.bad == 0 && rateGrade.clutchChatter == 0
			&& Near(rateGrade.forward, grade.forward, 0.04f)
			&& Near(rateGrade.distance, grade.distance, 0.04f)
			&& Matches(kTurnLeft, rateTurn, turn);
	}
	bool profile = std::fabs(p.mass - 1500.0f) < 0.001f
		&& std::fabs(p.frontDistance * 70.0f - 106.18f) < 0.001f
		&& std::fabs(p.rearDistance * 70.0f - 72.18f) < 0.001f
		&& std::fabs(p.halfTrack * 70.0f - 62.0f) < 0.001f
		&& std::fabs(p.engineTorque - 213.0f) < 0.001f
		&& std::fabs(p.brakeTorque - 5692.0f) < 0.001f;
	bool loads = stepped && std::fabs(state.sumLoad - p.mass * 9.81f) < 0.5f
		&& std::fabs(frontShare - expectedFrontShare) < 0.0001f
		&& frontShare > 0.40f && frontShare < 0.41f;
	bool symmetry = Valid(turn) && Valid(mirror)
		&& Near(turn.forward, mirror.forward, 0.01f)
		&& Near(turn.left, -mirror.left, 0.01f)
		&& Near(turn.yaw, -mirror.yaw, 0.01f)
		&& Near(turn.lateralDistance, -mirror.lateralDistance, 0.01f);
	bool behavior = launch.bad == 0 && grade.bad == 0 && boost.bad == 0
		&& reverse.bad == 0 && launch.clutchChatter == 0
		&& grade.clutchChatter == 0 && boost.clutchChatter == 0
		&& reverse.clutchChatter == 0
		&& launch.forward > oldLaunch.forward - 0.75f
		&& grade.forward > oldGrade.forward - 0.75f
		&& boost.forward > grade.forward + 0.75f
		&& reverse.forward < -1.0f
		&& launch.maxSlip <= oldLaunch.maxSlip + 0.10f
		&& grade.maxSlip <= oldGrade.maxSlip + 0.10f
		&& std::fabs(turn.yaw) < std::fabs(oldTurn.yaw) * 1.35f;
	bool pass = profile && loads && rates && symmetry && behavior;
	std::printf("hotrod profile mass %.0f geom %.2f/%.2f/%.2f load %.3f launch %.2f/%.2f grade %.2f/%.2f boost %.2f reverse %.2f turn %.3f/%.3f left %.3f %s\n",
		p.mass, p.frontDistance * 70.0f, p.rearDistance * 70.0f,
		p.halfTrack * 70.0f, frontShare, oldLaunch.forward, launch.forward,
		oldGrade.forward, grade.forward, boost.forward, reverse.forward,
		oldTurn.yaw, turn.yaw, turn.left, pass ? "PASS" : "FAIL");
	return pass;
}

static Parameters BuggyProfile(bool calibrated)
{
	Parameters p;
	p.mass = calibrated ? 1200.0f : 1500.0f;
	p.frontDistance = (calibrated ? 127.75f : 120.0f) / 70.0f;
	p.rearDistance = (calibrated ? 80.0f : 90.0f) / 70.0f;
	p.halfTrack = (calibrated ? 73.0f : 70.0f) / 70.0f;
	p.cgHeight = 42.0f / 70.0f;
	p.inertiaScale = 1.45f;
	p.wheelRadiusF = 30.5f / 70.0f;
	p.wheelRadiusR = 34.5f / 70.0f;
	p.loadSensitivity = 0.82f;
	p.gearCount = 2;
	float topSpeed = 1582.0f / 70.0f;
	float reverseSpeed = 450.0f / 70.0f;
	float maxOmega = RPMToOmega(p.engineMaxRPM);
	float topCombined = maxOmega * p.wheelRadiusR / topSpeed;
	p.gearRatio[0] = topCombined * 2.0f / p.finalDrive;
	p.gearRatio[1] = topCombined / p.finalDrive;
	p.reverseRatio = maxOmega * p.wheelRadiusR / reverseSpeed / p.finalDrive;
	p.engineTorque = calibrated ? 228.0f : 285.0f;
	p.engineInertia = 0.32f + p.engineTorque * 0.0002f;
	p.clutchCapacity = p.engineTorque * 1.65f;
	p.boostTorque = 0.90f / 0.63f;
	p.brakeTorque = calibrated ? 5512.0f : 6890.0f;
	float equilibriumOmega = RPMToOmega(p.engineMaxRPM * 0.92f);
	float equilibriumTorque = p.engineTorque * TorqueCurve(p, equilibriumOmega);
	float wheelForce = equilibriumTorque * topCombined * p.drivelineEfficiency
		/ p.wheelRadiusR;
	p.aeroDrag = (wheelForce - p.rollingResistance * p.mass * 9.81f)
		/ (topSpeed * topSpeed);
	return p;
}

static bool BuggyProfileGate()
{
	Parameters old = BuggyProfile(false);
	Parameters p = BuggyProfile(true);
	DriveResult oldLaunch = RunDrive(kDriveLaunch, 75, 0.68f, false, 2, &old);
	DriveResult launch = RunDrive(kDriveLaunch, 75, 0.68f, false, 2, &p);
	DriveResult oldGrade = RunDrive(kDriveGrade, 75, 0.68f, false, 2, &old);
	DriveResult grade = RunDrive(kDriveGrade, 75, 0.68f, false, 2, &p);
	DriveResult boost = RunDrive(kDriveBoost, 75, 0.68f, false, 2, &p);
	DriveResult reverse = RunDrive(kDriveReverse, 75, 0.68f, false, 2, &p);

	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.prescribedLongitudinal = true;
	SetSupport(input, true);
	bool stepped = StepFrame(state, p, input);
	float frontLoad = state.patch[0].normalLoad + state.patch[1].normalLoad;
	float frontShare = frontLoad / state.sumLoad;
	float expectedFrontShare = p.rearDistance / (p.frontDistance + p.rearDistance);
	bool rates = true;
	const int testRates[] = { 30, 60, 120 };
	for (int rate : testRates) {
		DriveResult result = RunDrive(kDriveGrade, rate, 0.68f, false, 2, &p);
		rates = rates && result.bad == 0 && result.clutchChatter == 0
			&& Near(result.forward, grade.forward, 0.04f)
			&& Near(result.distance, grade.distance, 0.04f);
	}
	bool profile = std::fabs(p.mass - 1200.0f) < 0.001f
		&& std::fabs(p.frontDistance * 70.0f - 127.75f) < 0.001f
		&& std::fabs(p.rearDistance * 70.0f - 80.0f) < 0.001f
		&& std::fabs(p.halfTrack * 70.0f - 73.0f) < 0.001f
		&& std::fabs(p.engineTorque / p.mass - old.engineTorque / old.mass) < 0.0001f
		&& std::fabs(p.brakeTorque / p.mass - old.brakeTorque / old.mass) < 0.0001f;
	bool loads = stepped && std::fabs(state.sumLoad - p.mass * 9.81f) < 0.5f
		&& std::fabs(frontShare - expectedFrontShare) < 0.0001f
		&& frontShare > 0.38f && frontShare < 0.39f;
	bool behavior = launch.bad == 0 && grade.bad == 0 && boost.bad == 0
		&& reverse.bad == 0 && launch.clutchChatter == 0
		&& grade.clutchChatter == 0 && boost.clutchChatter == 0
		&& reverse.clutchChatter == 0
		&& launch.forward > oldLaunch.forward - 0.75f
		&& grade.forward > oldGrade.forward - 0.75f
		&& boost.forward >= grade.forward
		&& reverse.forward < -1.0f
		&& launch.maxSlip <= oldLaunch.maxSlip + 0.10f
		&& grade.maxSlip <= oldGrade.maxSlip + 0.10f;
	bool pass = profile && loads && rates && behavior;
	std::printf("buggy profile  mass %.0f geom %.2f/%.2f/%.2f load %.3f launch %.2f/%.2f grade %.2f/%.2f boost %.2f reverse %.2f slip %.2f/%.2f %s\n",
		p.mass, p.frontDistance * 70.0f, p.rearDistance * 70.0f,
		p.halfTrack * 70.0f, frontShare, oldLaunch.forward, launch.forward,
		oldGrade.forward, grade.forward, boost.forward, reverse.forward,
		oldLaunch.maxSlip, launch.maxSlip, pass ? "PASS" : "FAIL");
	return pass;
}

static Parameters AuthoredHotrodDrivetrain()
{
	Parameters p;
	p.mass = 1500.0f;
	p.frontDistance = 111.608f / 70.0f;
	p.rearDistance = 75.866f / 70.0f;
	p.halfTrack = 60.665f / 70.0f;
	p.wheelRadiusF = 25.751f / 70.0f;
	p.wheelRadiusR = 28.5f / 70.0f;
	p.gearCount = 4;
	p.finalDrive = 3.55f;
	p.gearRatio[0] = 8.527f;
	p.gearRatio[1] = 5.042f;
	p.gearRatio[2] = 2.977f;
	p.gearRatio[3] = 1.761f;
	p.reverseRatio = 8.41f;
	p.engineIdleRPM = 800.0f;
	p.engineMaxRPM = 6000.0f;
	p.shiftDownRPM = 1800.0f;
	p.shiftUpLightRPM = 2800.0f;
	p.shiftUpFullRPM = 5300.0f;
	p.shiftUpTime = 0.30f;
	p.shiftDownTime = 0.22f;
	p.shiftCooldown = 0.32f;
	p.limiterShiftDwell = 0.20f;
	p.reverseMaxSpeed = 450.0f / 70.0f;
	p.engineTorque = 213.0f;
	p.engineInertia = 0.32f + p.engineTorque * 0.0002f;
	p.clutchCapacity = p.engineTorque * 1.65f;
	p.boostTorque = 0.50f / 0.33f;
	p.brakeTorque = 5692.0f;
	p.aeroDrag = CalibrateAeroDrag(p, 1862.0f / 70.0f);
	return p;
}

static Parameters AuthoredCorvegaDrivetrain()
{
	Parameters p;
	p.mass = 1850.0f;
	p.wheelRadiusR = 25.889f / 70.0f;
	p.gearCount = 3;
	p.finalDrive = 3.55f;
	p.gearRatio[0] = 8.254f;
	p.gearRatio[1] = 3.437f;
	p.gearRatio[2] = 1.308f;
	p.engineIdleRPM = 700.0f;
	p.engineMaxRPM = 5000.0f;
	p.shiftDownRPM = 1400.0f;
	p.shiftUpLightRPM = 2200.0f;
	p.shiftUpFullRPM = 4400.0f;
	p.shiftUpTime = 0.36f;
	p.shiftCooldown = 0.38f;
	p.limiterShiftDwell = 0.22f;
	p.engineTorque = 235.0f;
	p.engineInertia = 0.32f + p.engineTorque * 0.0002f;
	p.clutchCapacity = p.engineTorque * 1.65f;
	return p;
}

static Parameters AuthoredBuggyDrivetrain()
{
	Parameters p;
	p.mass = 1200.0f;
	p.frontDistance = 127.75f / 70.0f;
	p.rearDistance = 80.0f / 70.0f;
	p.halfTrack = 73.0f / 70.0f;
	p.wheelRadiusF = 35.216f / 70.0f;
	p.wheelRadiusR = 36.848f / 70.0f;
	p.gearCount = 4;
	p.finalDrive = 4.10f;
	p.gearRatio[0] = 7.493f;
	p.gearRatio[1] = 4.634f;
	p.gearRatio[2] = 3.350f;
	p.gearRatio[3] = 2.380f;
	p.reverseRatio = 10.49f;
	p.engineIdleRPM = 900.0f;
	p.engineMaxRPM = 6500.0f;
	p.shiftDownRPM = 2200.0f;
	p.shiftUpLightRPM = 3300.0f;
	p.shiftUpFullRPM = 5600.0f;
	p.shiftUpTime = 0.26f;
	p.shiftDownTime = 0.20f;
	p.shiftCooldown = 0.28f;
	p.limiterShiftDwell = 0.18f;
	p.reverseMaxSpeed = 450.0f / 70.0f;
	p.engineTorque = 228.0f;
	p.engineInertia = 0.32f + p.engineTorque * 0.0002f;
	p.clutchCapacity = p.engineTorque * 1.65f;
	p.boostTorque = 0.90f / 0.63f;
	p.brakeTorque = 5512.0f;
	p.aeroDrag = CalibrateAeroDrag(p, 1582.0f / 70.0f);
	return p;
}

static bool DrivetrainContractGate()
{
	Parameters hotrod = AuthoredHotrodDrivetrain();
	Parameters buggy = AuthoredBuggyDrivetrain();
	DriveResult hotrodTop = RunDrive(kDriveTop, 75, 0.68f, false, 1, &hotrod);
	DriveResult buggyTop = RunDrive(kDriveTop, 75, 0.68f, false, 1, &buggy);
	DriveResult buggyGrade = RunDrive(kDriveGrade, 75, 0.68f, false, 1, &buggy);
	DriveResult buggyBoost = RunDrive(kDriveBoost, 75, 0.68f, false, 1, &buggy);
	float hotrodTarget = 1862.0f / 70.0f;
	float buggyTarget = 1582.0f / 70.0f;
	float hotrodTargetRPM = RoadCoupledRPM(hotrodTarget, hotrod.wheelRadiusR,
		hotrod.gearRatio[3] * hotrod.finalDrive);
	float buggyTargetRPM = RoadCoupledRPM(buggyTarget, buggy.wheelRadiusR,
		buggy.gearRatio[3] * buggy.finalDrive);
	bool rates = true;
	const int testRates[] = { 30, 60, 75, 120 };
	for (int hz : testRates) {
		DriveResult hotrodRate = RunDrive(kDriveTop, hz, 0.68f, false, 1, &hotrod);
		DriveResult buggyRate = RunDrive(kDriveTop, hz, 0.68f, false, 1, &buggy);
		rates = rates && hotrodRate.bad == 0 && buggyRate.bad == 0
			&& hotrodRate.gear == 4 && buggyRate.gear == 4
			&& hotrodRate.shifts == 3 && buggyRate.shifts == 3
			&& Near(hotrodRate.forward, hotrodTop.forward, 0.03f)
			&& Near(buggyRate.forward, buggyTop.forward, 0.03f)
			&& Near(hotrodRate.rpm, hotrodTop.rpm, 0.03f)
			&& Near(buggyRate.rpm, buggyTop.rpm, 0.03f);
	}
	Parameters direct = buggy;
	direct.bicycle = true;
	direct.directDrive = true;
	direct.gearCount = 6;
	direct.finalDrive = 1.0f;
	direct.gearRatio[0] = 1.0f;
	direct.engineIdleRPM = 0;
	direct.engineMaxRPM = 3200.0f;
	direct.engineTorque = 8.5f;
	direct.engineFriction = 0.30f;
	direct.engineFrictionRPM = 0.10f;
	direct.engineIdleTorque = 0;
	direct.engineIdleGain = 0;
	direct.clutchCapacity = direct.engineTorque * 1.65f;
	direct.aeroDrag = 2.2f;
	DriveResult directRun = RunDrive(kDriveTop, 75, 0.68f, false, 1, &direct);
	Parameters six = hotrod;
	six.gearCount = 6;
	six.gearRatio[4] = 1.30f;
	six.gearRatio[5] = 1.05f;
	State sixState;
	Reset(sixState, six);
	sixState.gear = 6;
	float sixRatio = TransmissionRatio(sixState, six);
	Parameters alternate = hotrod;
	alternate.gearRatio[3] *= 0.75f;
	float alternateRPM = RoadCoupledRPM(hotrodTarget, alternate.wheelRadiusR,
		alternate.gearRatio[3] * alternate.finalDrive);
	float alternateDrag = CalibrateAeroDrag(alternate, hotrodTarget);
	DriveResult reverse = RunDrive(kDriveReverse, 75, 0.68f, false, 1, &hotrod);
	bool pass = rates && hotrodTop.bad == 0 && buggyTop.bad == 0
		&& hotrodTop.limiterTime < 0.05f && buggyTop.limiterTime < 0.05f
		&& hotrodTop.maxRPM < hotrod.engineMaxRPM * 0.965f
		&& buggyTop.maxRPM < buggy.engineMaxRPM * 0.965f
		&& hotrodTargetRPM < hotrod.engineMaxRPM * 0.90f
		&& buggyTargetRPM < buggy.engineMaxRPM * 0.90f
		&& std::fabs(hotrodTop.forward - hotrodTarget) < 1.5f
		&& std::fabs(buggyTop.forward - buggyTarget) < 1.0f
		&& buggyGrade.bad == 0 && buggyGrade.shifts <= 1 && buggyBoost.bad == 0
		&& directRun.bad == 0 && directRun.gear == 1 && directRun.shifts == 0
		&& GearCount(direct) == 1 && GearCount(six) == 6
		&& Near(sixRatio, six.gearRatio[5] * six.finalDrive, 0.0001f)
		&& std::fabs(alternateRPM - hotrodTargetRPM) > 500.0f
		&& std::fabs(alternateDrag - hotrod.aeroDrag) > 0.10f
		&& reverse.forward < -1.0f
		&& reverse.forward > -hotrod.reverseMaxSpeed * 1.10f;
	std::printf("drivetrain v3 hotrod %.2f/%.0f/%.0f g%u s%u buggy %.2f/%.0f/%.0f g%u s%u hill %.2f/s%u boost %.2f m %.1f/%.1f direct g%u/s%u six %.2f map %.0f/%.0f reverse %.2f rates %u %s\n",
		hotrodTop.forward, hotrodTop.rpm, hotrodTop.maxRPM,
		hotrodTop.gear, hotrodTop.shifts,
		buggyTop.forward, buggyTop.rpm, buggyTop.maxRPM,
		buggyTop.gear, buggyTop.shifts, buggyGrade.forward, buggyGrade.shifts,
		buggyBoost.forward,
		buggyGrade.distance, buggyBoost.distance,
		directRun.gear, directRun.shifts,
		sixRatio, hotrodTargetRPM, alternateRPM, reverse.forward,
		rates ? 1 : 0, pass ? "PASS" : "FAIL");
	return pass;
}

static bool AirborneDrivetrainIsolationGate()
{
	Parameters p = AuthoredBuggyDrivetrain();
	p.tractionControl = false;
	State powered, coast, stationary;
	Reset(powered, p);
	powered.forward = 8.0f;
	for (int w = 0; w < kPatchCount; w++) {
		float radius = w < 2 ? p.wheelRadiusF : p.wheelRadiusR;
		powered.patch[w].wheelOmega = powered.forward / radius;
	}
	coast = powered;
	Reset(stationary, p);
	FrameInput poweredInput, coastInput, stationaryInput;
	poweredInput.dt = coastInput.dt = stationaryInput.dt = 1.0f / 75.0f;
	poweredInput.drivetrain = coastInput.drivetrain = stationaryInput.drivetrain = true;
	poweredInput.integrate = coastInput.integrate = stationaryInput.integrate = true;
	poweredInput.engineOn = coastInput.engineOn = stationaryInput.engineOn = true;
	poweredInput.normalAcceleration = coastInput.normalAcceleration
		= stationaryInput.normalAcceleration = 9.81f;
	poweredInput.positivePowerAllowed = stationaryInput.positivePowerAllowed = true;
	poweredInput.throttle = stationaryInput.throttle = 1.0f;
	poweredInput.driveDirection = stationaryInput.driveDirection = 1.0f;
	SetSupport(poweredInput, false);
	SetSupport(coastInput, false);
	SetSupport(stationaryInput, false);
	float maximumBodyDifference = 0;
	float maximumContactAcceleration = 0;
	bool valid = true;
	for (int frame = 0; frame < 300; frame++) {
		valid = StepFrame(powered, p, poweredInput)
			&& StepFrame(coast, p, coastInput)
			&& StepFrame(stationary, p, stationaryInput) && valid;
		float bodyDifference = std::fabs(powered.forward - coast.forward);
		if (bodyDifference > maximumBodyDifference)
			maximumBodyDifference = bodyDifference;
		float contactAcceleration = std::fabs(powered.contactAccelerationLong);
		if (contactAcceleration > maximumContactAcceleration)
			maximumContactAcceleration = contactAcceleration;
	}
	float poweredRear = (std::fabs(powered.patch[2].wheelOmega)
		+ std::fabs(powered.patch[3].wheelOmega)) * 0.5f;
	float coastRear = (std::fabs(coast.patch[2].wheelOmega)
		+ std::fabs(coast.patch[3].wheelOmega)) * 0.5f;
	bool unsupported = powered.sumLoad == 0
		&& !powered.patch[0].supported && !powered.patch[1].supported
		&& !powered.patch[2].supported && !powered.patch[3].supported;
	bool noTyreForce = powered.patch[0].forceLong == 0
		&& powered.patch[1].forceLong == 0
		&& powered.patch[2].forceLong == 0
		&& powered.patch[3].forceLong == 0;
	bool pass = valid && unsupported && noTyreForce
		&& poweredRear > coastRear + 5.0f
		&& maximumBodyDifference < 0.00001f
		&& maximumContactAcceleration < 0.00001f
		&& std::fabs(stationary.forward) < 0.00001f
		&& std::fabs(stationary.contactAccelerationLong) < 0.00001f
		&& powered.nanCount == 0 && coast.nanCount == 0 && stationary.nanCount == 0;
	std::printf("air drive      rear %.2f/%.2f bodyDiff %.6f contact %.6f stationary %.6f %s\n",
		poweredRear, coastRear, maximumBodyDifference, maximumContactAcceleration,
		stationary.forward, pass ? "PASS" : "FAIL");
	return pass;
}

static bool AdaptiveDownshiftGate()
{
	Parameters p = AuthoredHotrodDrivetrain();
	FrameInput input;
	input.engineOn = true;
	input.drivetrain = true;
	input.throttle = 1.0f;
	input.driveDirection = 1.0f;

	State crawl;
	Reset(crawl, p);
	SeedSpeed(crawl, p, 1.0f, 4);
	crawl.sumLoad = p.mass * 9.81f;
	PrepareDrivetrain(crawl, p, input, 1.0f / 120.0f);
	bool crawlFirst = crawl.gear == 1 && crawl.pendingGear == 1
		&& crawl.shiftFromGear == 4 && crawl.shiftReason == kShiftCrawl
		&& crawl.shiftTimer <= 0;

	State demand;
	Reset(demand, p);
	SeedSpeed(demand, p, 10.0f, 4);
	demand.sumLoad = p.mass * 9.81f;
	PrepareDrivetrain(demand, p, input, 1.0f / 120.0f);
	bool skipKickdown = demand.gear == 4 && demand.pendingGear == 2
		&& demand.shiftTimer > 0 && demand.shiftReason == kShiftKickdown
		&& demand.nextGearRPM > p.shiftDownRPM;

	State coast;
	Reset(coast, p);
	SeedSpeed(coast, p, 10.0f, 4);
	coast.sumLoad = p.mass * 9.81f;
	input.throttle = 0;
	input.driveDirection = 0;
	PrepareDrivetrain(coast, p, input, 1.0f / 120.0f);
	bool coastDown = coast.pendingGear == 3 && coast.shiftReason == kShiftLowRPM;

	State slip;
	Reset(slip, p);
	SeedSpeed(slip, p, 10.0f, 4);
	slip.sumLoad = p.mass * 9.81f;
	slip.patch[2].slipRatio = slip.patch[3].slipRatio = 0.50f;
	input.throttle = 1.0f;
	input.driveDirection = 1.0f;
	PrepareDrivetrain(slip, p, input, 1.0f / 120.0f);
	bool slipGuard = slip.pendingGear == 4 && slip.shiftTimer <= 0
		&& slip.shiftSlipBlocked;

	Parameters buggy = AuthoredBuggyDrivetrain();
	State reapplied;
	Reset(reapplied, buggy);
	SeedSpeed(reapplied, buggy, 17.0f, 4);
	reapplied.sumLoad = buggy.mass * 9.81f;
	input.throttle = 1.0f;
	input.boost = false;
	PrepareDrivetrain(reapplied, buggy, input, 1.0f / 120.0f);
	bool reappliedKickdown = reapplied.gear == 4 && reapplied.pendingGear == 3
		&& reapplied.shiftReason == kShiftKickdown && reapplied.shiftTimer > 0;

	State light;
	Reset(light, buggy);
	SeedSpeed(light, buggy, 17.0f, 4);
	light.sumLoad = buggy.mass * 9.81f;
	input.throttle = 0.50f;
	PrepareDrivetrain(light, buggy, input, 1.0f / 120.0f);
	bool lightHold = light.pendingGear == 4 && light.shiftTimer <= 0;

	State analogue;
	Reset(analogue, buggy);
	SeedSpeed(analogue, buggy, 17.0f, 4);
	analogue.sumLoad = buggy.mass * 9.81f;
	input.throttle = 0.50f;
	PrepareDrivetrain(analogue, buggy, input, 1.0f / 120.0f);
	input.throttle = 0.70f;
	PrepareDrivetrain(analogue, buggy, input, 1.0f / 120.0f);
	bool analogueKickdown = analogue.pendingGear == 3
		&& analogue.shiftReason == kShiftKickdown && analogue.shiftTimer > 0;

	State boosted;
	Reset(boosted, buggy);
	SeedSpeed(boosted, buggy, 16.5f, 4);
	boosted.sumLoad = buggy.mass * 9.81f;
	boosted.previousThrottle = 0.50f;
	input.throttle = 0.50f;
	input.boost = true;
	PrepareDrivetrain(boosted, buggy, input, 1.0f / 120.0f);
	bool boostKickdown = boosted.gear == 4 && boosted.pendingGear == 3
		&& boosted.shiftReason == kShiftKickdown && boosted.shiftTimer > 0;

	State fast;
	Reset(fast, buggy);
	SeedSpeed(fast, buggy, 25.0f, 4);
	fast.sumLoad = buggy.mass * 9.81f;
	input.throttle = 1.0f;
	input.boost = true;
	PrepareDrivetrain(fast, buggy, input, 1.0f / 120.0f);
	bool fastHold = fast.pendingGear == 4 && fast.shiftTimer <= 0;
	input.boost = false;

	State steady;
	Reset(steady, buggy);
	SeedSpeed(steady, buggy, 17.0f, 4);
	steady.sumLoad = buggy.mass * 9.81f;
	steady.previousThrottle = 1.0f;
	steady.kickdownArmed = false;
	input.throttle = 1.0f;
	PrepareDrivetrain(steady, buggy, input, 1.0f / 120.0f);
	bool steadyHold = steady.pendingGear == 4 && steady.shiftTimer <= 0;

	Parameters corvega = AuthoredCorvegaDrivetrain();
	State limiter;
	Reset(limiter, corvega);
	SeedSpeed(limiter, corvega, 15.4f, 2);
	limiter.sumLoad = corvega.mass * 9.81f;
	limiter.engineOmega = RPMToOmega(4925.0f);
	limiter.limiterDwell = corvega.limiterShiftDwell;
	input.throttle = 1.0f;
	input.driveDirection = 1.0f;
	PrepareDrivetrain(limiter, corvega, input, 1.0f / 120.0f);
	float ordinaryFloor = (corvega.shiftDownRPM
		+ (corvega.shiftUpLightRPM - corvega.shiftDownRPM) * 0.45f) * 1.12f;
	bool limiterEscape = limiter.gear == 2 && limiter.pendingGear == 3
		&& limiter.shiftReason == kShiftLimiterEscape && limiter.shiftTimer > 0
		&& limiter.nextGearRPM > corvega.shiftDownRPM
		&& limiter.nextGearRPM < ordinaryFloor;

	Parameters collapse = corvega;
	collapse.gearRatio[2] = 0.80f;
	State limiterHold;
	Reset(limiterHold, collapse);
	SeedSpeed(limiterHold, collapse, 15.4f, 2);
	limiterHold.sumLoad = collapse.mass * 9.81f;
	limiterHold.engineOmega = RPMToOmega(4925.0f);
	limiterHold.limiterDwell = collapse.limiterShiftDwell;
	PrepareDrivetrain(limiterHold, collapse, input, 1.0f / 120.0f);
	bool limiterCollapseHold = limiterHold.pendingGear == 2
		&& limiterHold.shiftTimer <= 0
		&& limiterHold.nextGearRPM < collapse.shiftDownRPM;

	State sync;
	Reset(sync, p);
	SeedSpeed(sync, p, 6.0f, 1);
	sync.engineOmega = RPMToOmega(5200.0f);
	sync.sumLoad = p.mass * 9.81f;
	BeginShift(sync, 2, p.shiftUpTime, kShiftFullLoad, p.shiftCooldown);
	float peakRPM = 0;
	float middleRPM = 0;
	float minimumScale = 1.0f;
	float negativeSync = 0;
	float handoverTime = 0;
	for (int step = 0; step < 36; step++) {
		PrepareDrivetrain(sync, p, input, 1.0f / 120.0f);
		float rpm = OmegaToRPM(sync.engineOmega);
		if (rpm > peakRPM) peakRPM = rpm;
		if (sync.shiftTorqueScale < minimumScale) minimumScale = sync.shiftTorqueScale;
		if (sync.shiftSyncTorque < negativeSync) negativeSync = sync.shiftSyncTorque;
		if (step == 14) middleRPM = rpm;
		if (handoverTime == 0 && sync.shiftChanged) handoverTime = (step + 1) / 120.0f;
	}
	float synchronizedRPM = OmegaToRPM(sync.engineOmega);
	bool synchronized = peakRPM <= 5220.0f && middleRPM > 4000.0f
		&& synchronizedRPM < middleRPM && synchronizedRPM < 3900.0f
		&& handoverTime >= 0.14f && handoverTime <= 0.17f
		&& minimumScale < 0.10f
		&& negativeSync <= -p.engineTorque * 1.20f
		&& negativeSync >= -p.engineTorque * 1.251f;

	bool pass = crawlFirst && skipKickdown && coastDown && slipGuard
		&& reappliedKickdown && lightHold && analogueKickdown
		&& boostKickdown && fastHold
		&& steadyHold && limiterEscape && limiterCollapseHold && synchronized;
	std::printf("downshift      crawl %u->%u demand %u>%u %.0frpm coast %u slip %u reapply %u>%u light %u analogue %u boost %u>%u fast %u steady %u limiter %u/%.0f hold %u/%.0f sync %.0f/%.0f/%.0f tq %.0f cut %.2f hand %.3f %s\n",
		crawl.shiftFromGear, crawl.gear, demand.gear, demand.pendingGear,
		demand.nextGearRPM, coast.pendingGear, slip.shiftSlipBlocked ? 1 : 0,
		reapplied.gear, reapplied.pendingGear, light.pendingGear, analogue.pendingGear,
		boosted.gear, boosted.pendingGear, fast.pendingGear, steady.pendingGear,
		limiter.pendingGear, limiter.nextGearRPM,
		limiterHold.pendingGear, limiterHold.nextGearRPM,
		peakRPM, middleRPM, synchronizedRPM, negativeSync, minimumScale,
		handoverTime, pass ? "PASS" : "FAIL");
	return pass;
}

static bool GradeProjectionGate()
{
	const float pitch = 0.45f;
	float uphill = RoadPitchGradeAcceleration(pitch);
	float downhill = RoadPitchGradeAcceleration(-pitch);
	float force = uphill * 1500.0f;
	float contactMid = ContactSupport(144.0f, 118.0f, 170.0f);
	float gradeMid = RoadGradeSupport(1.0f, 1.0f, 0.5f, 0.5f);
	bool pass = std::fabs(uphill + downhill) < 0.0001f
		&& std::fabs(RoadPitchGradeAcceleration(0)) < 0.0001f
		&& force < -6399.0f && force > -6401.0f
		&& std::fabs(contactMid - 0.5f) < 0.0001f
		&& std::fabs(gradeMid - 0.5f) < 0.0001f
		&& RoadGradeSupport(1.0f, 1.0f, 0, 0) == 0;
	std::printf("grade projection %.3f m/s2 %.0f N support %.2f/%.2f %s\n",
		uphill, force, contactMid, gradeMid, pass ? "PASS" : "FAIL");
	return pass;
}

static bool PlaneContactGate()
{
	const float pitch = 0.72f;
	const float roll = 0.10f;
	const float anchor = 92.0f;
	const float forward[4] = { 120.0f, 120.0f, -90.0f, -90.0f };
	const float lateral[4] = { -70.0f, 70.0f, -70.0f, 70.0f };
	const float expected = anchor / std::sqrt(1.0f + std::tan(pitch) * std::tan(pitch)
		+ std::tan(roll) * std::tan(roll));
	float minDistance = 1000.0f, maxDistance = -1000.0f;
	float cappedMin = 1000.0f, cappedMax = -1000.0f;
	for (int w = 0; w < 4; w++) {
		float groundZ = std::tan(pitch) * forward[w] - std::tan(roll) * lateral[w];
		float distance = PlaneNormalDistance(0, anchor, groundZ,
			forward[w], lateral[w], pitch, roll);
		float capped = PlaneNormalDistance(0, anchor, groundZ,
			forward[w], lateral[w], 0.45f, roll);
		if (distance < minDistance) minDistance = distance;
		if (distance > maxDistance) maxDistance = distance;
		if (capped < cappedMin) cappedMin = capped;
		if (capped > cappedMax) cappedMax = capped;
	}
	bool pass = std::fabs(minDistance - expected) < 0.001f
		&& std::fabs(maxDistance - expected) < 0.001f
		&& maxDistance - minDistance < 0.001f
		&& cappedMax - cappedMin > 50.0f;
	std::printf("plane contact %.2f/%.2f expected %.2f capped split %.2f %s\n",
		minDistance, maxDistance, expected, cappedMax - cappedMin, pass ? "PASS" : "FAIL");
	return pass;
}

static bool RigidDeckCalibrationGate()
{
	const float frontRide = 20.7f;
	const float rearRide = 33.5f;
	const float frontDistance = 14.585f;
	const float rearDistance = 14.585f;
	const float restLength = 18.0f;
	const float wheelRadius = 1.941f;
	float planeRide = 0;
	bool planeValid = PlaneRideDatum(frontRide, rearRide, frontDistance,
		rearDistance, -5.0f, 90.0f, 0.80f, planeRide);
	float anchor = restLength + wheelRadius - planeRide;
	float slope = (rearRide - frontRide) / (frontDistance + rearDistance);
	float frontOrigin = anchor + slope * frontDistance;
	float rearOrigin = anchor - slope * rearDistance;
	float frontGround = -frontRide;
	float rearGround = -rearRide;
	float pitch = std::atan(slope);
	float frontNormal = PlaneNormalDistance(0, anchor, frontGround,
		frontDistance, 0, pitch, 0);
	float rearNormal = PlaneNormalDistance(0, anchor, rearGround,
		-rearDistance, 0, pitch, 0);
	float steepBikeRide = 0;
	bool steepBikeValid = PlaneRideDatum(30.0f, -11.2f, 43.029f, 43.029f,
		-5.0f, 90.0f, 0.80f, steepBikeRide);
	const float bikeWheelRadius = 24.5f;
	float bikeAnchor = 30.0f + bikeWheelRadius - steepBikeRide;
	float bikePitch = std::atan((-30.0f - 11.2f) / (43.029f + 43.029f));
	float bikeFrontDistance = PlaneNormalDistance(0, bikeAnchor, -30.0f,
		43.029f, 0, bikePitch, 0);
	float bikeRearDistance = PlaneNormalDistance(0, bikeAnchor, 11.2f,
		-43.029f, 0, bikePitch, 0);
	float bikeSpring = bikeFrontDistance - bikeWheelRadius;
	float badRide = 0;
	bool badHeight = PlaneRideDatum(100.0f, 100.0f, 43.029f, 43.029f,
		-5.0f, 90.0f, 0.80f, badRide);
	bool badGrade = PlaneRideDatum(60.0f, -60.0f, 43.029f, 43.029f,
		-5.0f, 90.0f, 0.80f, badRide);
	float tandemRide = 0;
	bool tandemValid = PlaneRideDatum(-7.4f, 25.0f, 163.309f, 193.789f,
		-5.0f, 90.0f, 0.80f, tandemRide);
	bool pass = planeValid && std::fabs(planeRide - 27.1f) < 0.001f
		&& std::fabs((frontOrigin - frontGround) - (rearOrigin - rearGround)) < 0.001f
		&& std::fabs(frontNormal - rearNormal) < 0.001f
		&& PlaneRideHeight(6.0f, 48.0f, 120.0f, 90.0f) == 30.0f
		&& steepBikeValid && std::fabs(steepBikeRide - 9.4f) < 0.001f
		&& std::fabs(bikeFrontDistance - bikeRearDistance) < 0.001f
		&& bikeSpring > 16.0f && bikeSpring < 44.0f
		&& tandemValid && std::fabs(tandemRide - 7.41725f) < 0.001f
		&& !badHeight && !badGrade;
	std::printf("rigid ride      raw %.1f/%.1f plane %.1f steep %.1f tandem %.1f spring %.1f origin %.2f/%.2f normal %.2f/%.2f %s\n",
		frontRide, rearRide, planeRide, steepBikeRide, tandemRide, bikeSpring, frontOrigin - frontGround,
		rearOrigin - rearGround, frontNormal, rearNormal, pass ? "PASS" : "FAIL");
	return pass;
}

static bool OneBodyRideCalibrationGate()
{
	const float frontRide = 3.9f;
	const float rearRide = 13.9f;
	const float frontDistance = 119.504f;
	const float rearDistance = 119.504f;
	const float restLength = 40.0f;
	const float wheelRadius = 27.0f;
	float planeRide = 0;
	bool planeValid = PlaneRideDatum(frontRide, rearRide, frontDistance,
		rearDistance, -5.0f, 90.0f, 0.80f, planeRide);
	float sharedAnchor = restLength + wheelRadius - planeRide;
	float frontGround = -frontRide;
	float rearGround = -rearRide;
	float pitch = std::atan((frontGround - rearGround)
		/ (frontDistance + rearDistance));
	float frontSeed = PlaneNormalDistance(0, sharedAnchor, frontGround,
		frontDistance, 0, pitch, 0) - wheelRadius;
	float rearSeed = PlaneNormalDistance(0, sharedAnchor, rearGround,
		-rearDistance, 0, pitch, 0) - wheelRadius;
	float flatGround = -planeRide;
	float sharedFrontFlat = sharedAnchor - flatGround - wheelRadius;
	float sharedRearFlat = sharedAnchor - flatGround - wheelRadius;
	float oldFrontAnchor = restLength + wheelRadius - frontRide;
	float oldRearAnchor = restLength + wheelRadius - rearRide;
	float oldFrontFlat = oldFrontAnchor - flatGround - wheelRadius;
	float oldRearFlat = oldRearAnchor - flatGround - wheelRadius;
	bool pass = planeValid && std::fabs(planeRide - 8.9f) < 0.001f
		&& std::fabs(frontSeed - rearSeed) < 0.001f
		&& frontSeed > 39.9f && frontSeed < 40.1f
		&& std::fabs(sharedFrontFlat - sharedRearFlat) < 0.001f
		&& std::fabs(oldFrontFlat - oldRearFlat - 10.0f) < 0.001f;
	std::printf("onebody ride    raw %.1f/%.1f plane %.1f seed %.1f/%.1f flat shared %.1f/%.1f old %.1f/%.1f %s\n",
		frontRide, rearRide, planeRide, frontSeed, rearSeed,
		sharedFrontFlat, sharedRearFlat, oldFrontFlat, oldRearFlat,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool PlaneCarrierGate()
{
	const float pitch = 0.72f;
	const float roll = 0.10f;
	const float forward = 8.0f;
	const float left = 2.0f;
	float carrierForward, carrierLeft;
	PlaneCarrierInput(forward, left, pitch, roll, carrierForward, carrierLeft);
	float p = std::tan(pitch), r = std::tan(roll);
	float normalLength2 = 1.0f + p * p + r * r;
	float normalDot = -p * carrierForward - r * carrierLeft;
	float projectedForward = carrierForward + p * normalDot / normalLength2;
	float projectedLeft = carrierLeft + r * normalDot / normalLength2;
	float projectedVertical = -normalDot / normalLength2;
	float pitchLength = std::sqrt(1.0f + p * p);
	float leftLength = pitchLength * std::sqrt(normalLength2);
	float recoveredForward = projectedForward / pitchLength
		+ projectedVertical * p / pitchLength;
	float recoveredLeft = projectedForward * (-r * p / leftLength)
		+ projectedLeft * ((1.0f + p * p) / leftLength)
		+ projectedVertical * (r / leftLength);
	float flatForward, flatLeft;
	PlaneCarrierInput(forward, left, 0, 0, flatForward, flatLeft);
	bool pass = std::fabs(recoveredForward - forward) < 0.001f
		&& std::fabs(recoveredLeft - left) < 0.001f
		&& std::fabs(flatForward - forward) < 0.001f
		&& std::fabs(flatLeft - left) < 0.001f
		&& carrierForward > forward / std::cos(pitch);
	std::printf("plane carrier in %.2f/%.2f projected %.2f/%.2f %s\n",
		carrierForward, carrierLeft, recoveredForward, recoveredLeft, pass ? "PASS" : "FAIL");
	return pass;
}

static bool BodyAttitudeGate()
{
	AirborneAttitude drifted;
	drifted.pitch = -47.8f; drifted.roll = 516.9f;
	float level[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	AirborneAttitude upright = BodyAttitude(level, drifted);
	const float a = 30.0f * 3.14159265f / 180.0f;
	float noseDown[9] = { std::cos(a), 0, std::sin(a), 0, 1, 0, -std::sin(a), 0, std::cos(a) };
	AirborneAttitude pitched = BodyAttitude(noseDown, drifted);
	float flipped[9] = { 1, 0, 0, 0, -1, 0, 0, 0, -1 };
	AirborneAttitude inverted = BodyAttitude(flipped, drifted);
	AirborneContact uprightContact = EvaluateAirborneContact(upright, 100, -20, 150, 150, 80, 42);
	AirborneContact driftContact = EvaluateAirborneContact(drifted, 100, -20, 150, 150, 80, 42);
	AirborneContact invertedContact = EvaluateAirborneContact(inverted, 100, -20, 150, 150, 80, 42);
	float tilt = std::cos(pitched.pitch * 0.0174532925f) * std::cos(pitched.roll * 0.0174532925f);
	AirborneAttitude kept = BodyAttitude(nullptr, drifted);
	bool pass = Near(upright.pitch, 0, 0.01f) && Near(upright.roll, 0, 0.01f)
		&& Near(std::fabs(pitched.pitch), 30, 0.05f) && Near(tilt, std::cos(a), 0.001f)
		&& uprightContact.wheelEligible && !driftContact.wheelEligible
		&& invertedContact.inverted && !invertedContact.wheelEligible
		&& Near(kept.roll, 516.9f, 0.01f);
	std::printf("body attitude upright %.1f/%.1f pitched %.1f tilt %.3f inverted roll %.0f eligible %u/%u/%u %s\n",
		upright.pitch, upright.roll, pitched.pitch, tilt, inverted.roll,
		uprightContact.wheelEligible ? 1u : 0u, driftContact.wheelEligible ? 1u : 0u,
		invertedContact.wheelEligible ? 1u : 0u, pass ? "PASS" : "FAIL");
	return pass;
}

static bool SurfaceNormalSpeedGate()
{
	const float slope = 30.0f * 3.14159265f / 180.0f;
	float flat = SurfaceNormalSpeed(-15.4f, 23.5f, 0.0f, 0.0f, 0.0f);
	float matched = SurfaceNormalSpeed(-15.4f, 23.5f, 0.0f, -slope, 0.0f);
	float headOn = SurfaceNormalSpeed(-15.4f, 23.5f, 0.0f, slope, 0.0f);
	float banked = SurfaceNormalSpeed(-6.0f, 0.0f, 10.0f, 0.0f, slope);
	float broken = SurfaceNormalSpeed(-6.0f, NAN, 0.0f, 0.0f, 0.0f);
	bool pass = Near(flat, -15.4f, 0.001f) && matched > -2.0f && matched < -1.0f
		&& headOn < -24.0f && banked < -10.0f && Near(broken, -6.0f, 0.001f);
	std::printf("surface normal speed flat %.2f matched slope %.2f head-on %.2f banked %.2f broken %.2f %s\n",
		flat, matched, headOn, banked, broken, pass ? "PASS" : "FAIL");
	return pass;
}

static bool ClearAirReachGate()
{
	float upright = HullReachBelow(0, 0, 1, 200, 80, 42);
	float inverted = HullReachBelow(0, 0, -1, 200, 80, 42);
	float side = HullReachBelow(0, 1, 0, 200, 80, 42);
	float nose = HullReachBelow(-1, 0, 0, 200, 80, 42);
	float broken = HullReachBelow(NAN, 0, 1, 200, 80, 42);
	LandingContactGate gate;
	gate.clearAir = true;
	bool grounded = !InClearAir(gate);
	gate.flight = true;
	bool flying = InClearAir(gate);
	bool pass = Near(upright, 0, 0.001f) && Near(inverted, 84, 0.001f) && Near(side, 80, 0.001f)
		&& Near(nose, 200, 0.001f) && broken > 1e29f && grounded && flying;
	std::printf("clear air reach upright %.0f inverted %.0f side %.0f nose %.0f gate %u/%u %s\n",
		upright, inverted, side, nose, grounded ? 1u : 0u, flying ? 1u : 0u, pass ? "PASS" : "FAIL");
	return pass;
}

static bool LandingContactGateTest()
{
	LandingContactGate gate;
	const float step = 1.0f / 75.0f;
	LandingContactEvent earlyRelease = AdvanceLandingContact(gate, false, false, 0, step);
	for (int frame = 0; frame < 4; frame++)
		AdvanceLandingContact(gate, false, false, 0, step);
	LandingContactEvent interrupted = AdvanceLandingContact(gate, true, true, 1.0f, step);
	bool microGapRejected = !gate.flight && gate.releaseTime == 0;
	LandingContactEvent takeoff = kLandingContactNone;
	for (int frame = 0; frame < 6; frame++)
		takeoff = AdvanceLandingContact(gate, false, false, 0, step);
	for (int frame = 0; frame < 55; frame++)
		AdvanceLandingContact(gate, false, false, 0, step);
	LandingContactEvent graze = AdvanceLandingContact(gate, true, false, 0.03f, step);
	LandingContactEvent abort = AdvanceLandingContact(gate, false, false, 0, step);
	bool sameFlight = gate.flight && !gate.candidate;
	for (int frame = 0; frame < 70; frame++)
		AdvanceLandingContact(gate, false, false, 0, step);
	LandingContactEvent finalCandidate = AdvanceLandingContact(gate, true, true, 0.08f, step);
	LandingContactEvent early = AdvanceLandingContact(gate, true, true, 0.28f, step);
	LandingContactEvent commit = AdvanceLandingContact(gate, true, true, 0.42f, step);
	LandingContactEvent held = AdvanceLandingContact(gate, true, true, 1.0f, step);
	LandingContactGate partial;
	for (int frame = 0; frame < 6; frame++)
		AdvanceLandingContact(partial, false, false, 0, step);
	AdvanceLandingContact(partial, true, false, 0.05f, step);
	LandingContactEvent partialCommit = kLandingContactNone;
	for (int frame = 0; frame < 9 && partialCommit != kLandingContactCommit; frame++)
		partialCommit = AdvanceLandingContact(partial, true, false, 0.65f, step);
	bool pass = earlyRelease == kLandingContactNone
		&& interrupted == kLandingContactNone && microGapRejected
		&& takeoff == kLandingContactTakeoff
		&& graze == kLandingContactCandidate
		&& abort == kLandingContactAbort && sameFlight
		&& finalCandidate == kLandingContactCandidate
		&& early == kLandingContactNone
		&& commit == kLandingContactCommit
		&& held == kLandingContactNone && !gate.flight
		&& partialCommit == kLandingContactCommit && !partial.flight;
	std::printf("landing contact release %u/%u/%u graze %u/%u same %u final %u/%u/%u held %u partial %u %s\n",
		earlyRelease, interrupted, takeoff, graze, abort, sameFlight ? 1 : 0, finalCandidate, early, commit, held,
		partialCommit, pass ? "PASS" : "FAIL");
	return pass;
}

static bool ContinuousFallTimerGate()
{
	float timer = AdvanceContinuousFallTimer(0, -8.0f, true, 0.40f);
	timer = AdvanceContinuousFallTimer(timer, -1.0f, true, 0.20f);
	bool continuousDescent = Near(timer, 0.40f, 0.0001f);
	timer = AdvanceContinuousFallTimer(timer, 2.0f, true, 0.10f);
	bool ascentResets = timer == 0;
	timer = AdvanceContinuousFallTimer(2.0f, -8.0f, false, 0.10f);
	bool supportResets = timer == 0;
	timer = AdvanceContinuousFallTimer(2.0f,
		std::numeric_limits<float>::quiet_NaN(), true, 0.10f);
	bool invalidResets = timer == 0;
	bool pass = continuousDescent && ascentResets && supportResets && invalidResets;
	std::printf("continuous fall descent %u ascent %u support %u invalid %u %s\n",
		continuousDescent ? 1 : 0, ascentResets ? 1 : 0,
		supportResets ? 1 : 0, invalidResets ? 1 : 0,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool LandingImpulseGate()
{
	LandingImpulseInput base;
	base.verticalSpeed = 10.0f;
	base.mass = 1500.0f;
	base.frontDistance = 120.0f / 70.0f;
	base.rearDistance = 90.0f / 70.0f;
	base.halfTrack = 1.0f;
	base.inertiaScale = 1.45f;

	LandingImpulseInput frontInput = base;
	frontInput.axle = -1;
	LandingImpulse front = ResolveLandingImpulse(frontInput);
	LandingImpulseInput rearInput = base;
	rearInput.axle = 1;
	LandingImpulse rear = ResolveLandingImpulse(rearInput);
	LandingImpulseInput leftInput = base;
	leftInput.side = -1;
	LandingImpulse left = ResolveLandingImpulse(leftInput);
	LandingImpulseInput rightInput = base;
	rightInput.side = 1;
	LandingImpulse right = ResolveLandingImpulse(rightInput);
	LandingImpulseInput chassisInput = base;
	chassisInput.chassis = true;
	LandingImpulse chassis = ResolveLandingImpulse(chassisInput);
	LandingImpulseInput bottomInput = chassisInput;
	bottomInput.bottomed = true;
	LandingImpulse bottom = ResolveLandingImpulse(bottomInput);
	LandingImpulseInput inertInput = frontInput;
	inertInput.inertiaScale = 2.5f;
	LandingImpulse inert = ResolveLandingImpulse(inertInput);
	LandingImpulseInput hugeInput = bottomInput;
	hugeInput.verticalSpeed = 30.0f;
	LandingImpulse huge = ResolveLandingImpulse(hugeInput);
	LandingImpulseInput invalidInput = base;
	invalidInput.mass = 0;
	LandingImpulse invalid = ResolveLandingImpulse(invalidInput);

	bool pass = front.valid && rear.valid && left.valid && right.valid
		&& chassis.valid && bottom.valid && inert.valid && huge.valid
		&& front.pitchRate > 0 && rear.pitchRate < 0
		&& left.rollRate > 0 && right.rollRate < 0
		&& std::fabs(front.rollRate) < 0.001f && std::fabs(left.pitchRate) < 0.001f
		&& chassis.reboundSpeed > front.reboundSpeed
		&& bottom.reboundSpeed > chassis.reboundSpeed
		&& std::fabs(chassis.pitchRate) < 0.001f && std::fabs(chassis.rollRate) < 0.001f
		&& std::fabs(inert.pitchRate) < std::fabs(front.pitchRate)
		&& huge.reboundSpeed <= 2.2001f && huge.restitution <= 0.1801f
		&& huge.reboundSpeed * huge.reboundSpeed
			< hugeInput.verticalSpeed * hugeInput.verticalSpeed
		&& !invalid.valid;
	std::printf("landing impulse rebound F/C/B %.2f/%.2f/%.2f rate F/R %.1f/%.1f L/R %.1f/%.1f %s\n",
		front.reboundSpeed, chassis.reboundSpeed, bottom.reboundSpeed,
		front.pitchRate, rear.pitchRate, left.rollRate, right.rollRate,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool LandingResponseGate()
{
	LandingResponseState state;
	float first = AuthorizeLandingResponse(state, 15.0f, 2.8f);
	float continuous = AuthorizeLandingResponse(state, 19.0f, 3.2f);
	const float step = 1.0f / 75.0f;
	bool early = false;
	for (int frame = 0; frame < 5; frame++)
		early = AdvanceLandingResponseSeparation(state, true, step) || early;
	AdvanceLandingResponseSeparation(state, false, step);
	bool rearmed = false;
	for (int frame = 0; frame < 6; frame++)
		rearmed = AdvanceLandingResponseSeparation(state, true, step) || rearmed;
	float weak = AuthorizeLandingResponse(state, 17.9f, 3.2f);
	float second = AuthorizeLandingResponse(state, 18.0f, 3.2f);
	bool secondRearm = false;
	for (int frame = 0; frame < 6; frame++)
		secondRearm = AdvanceLandingResponseSeparation(state, true, step) || secondRearm;
	float repeated = AuthorizeLandingResponse(state, 20.0f, 3.2f);
	float third = AuthorizeLandingResponse(state, 21.7f, 3.2f);
	float budget = LandingResponseBudgetSpeedSquared(state);
	bool timing = true;
	const float rates[] = { 30.0f, 60.0f, 75.0f, 120.0f };
	for (float rate : rates) {
		LandingResponseState timed;
		AuthorizeLandingResponse(timed, 10.0f, 3.0f);
		float frame = 1.0f / rate;
		float elapsed = 0;
		bool event = false;
		while (!event && elapsed < 0.2f) {
			event = AdvanceLandingResponseSeparation(timed, true, frame);
			elapsed += frame;
		}
		timing = timing && event && elapsed + 0.000001f >= 0.08f
			&& elapsed <= 0.08f + frame + 0.000001f;
	}
	bool interruptedSettle = false;
	for (int frame = 0; frame < 20; frame++)
		interruptedSettle = AdvanceLandingResponseSettling(state, true, step)
			|| interruptedSettle;
	AdvanceLandingResponseSettling(state, false, step);
	bool settled = false;
	for (int frame = 0; frame < 45; frame++)
		settled = AdvanceLandingResponseSettling(state, true, step) || settled;
	bool cleared = state.responseCount == 0 && state.reboundSpeedSquared == 0
		&& LandingResponseBudgetSpeedSquared(state) == 0;
	float fresh = AuthorizeLandingResponse(state, 10.0f, 2.4f);
	bool settleTiming = true;
	for (float rate : rates) {
		LandingResponseState timed;
		AuthorizeLandingResponse(timed, 10.0f, 2.0f);
		float frame = 1.0f / rate;
		float elapsed = 0;
		bool event = false;
		while (!event && elapsed < 1.0f) {
			event = AdvanceLandingResponseSettling(timed, true, frame);
			elapsed += frame;
		}
		settleTiming = settleTiming && event && elapsed + 0.000001f >= 0.60f
			&& elapsed <= 0.60f + frame + 0.000001f;
	}
	LandingImpulseInput episodeInput;
	episodeInput.verticalSpeed = 13.0f;
	episodeInput.mass = 1500.0f;
	episodeInput.frontDistance = 120.0f / 70.0f;
	episodeInput.rearDistance = 90.0f / 70.0f;
	episodeInput.halfTrack = 1.0f;
	episodeInput.inertiaScale = 1.45f;
	episodeInput.chassis = true;
	LandingResponseState episode;
	LandingImpulse episodeFirstImpulse = ResolveLandingImpulse(episodeInput);
	float episodeFirst = AuthorizeLandingResponse(episode, episodeInput.verticalSpeed,
		episodeFirstImpulse.reboundSpeed);
	for (int frame = 0; frame < 6; frame++)
		AdvanceLandingResponseSeparation(episode, true, step);
	episodeInput.verticalSpeed = 20.0f;
	LandingImpulse episodeSecondImpulse = ResolveLandingImpulse(episodeInput);
	float episodeSecond = AuthorizeLandingResponse(episode, episodeInput.verticalSpeed,
		episodeSecondImpulse.reboundSpeed);
	for (int frame = 0; frame < 6; frame++)
		AdvanceLandingResponseSeparation(episode, true, step);
	float episodeHop = AuthorizeLandingResponse(episode, 7.5f, 2.0f);
	bool episodeBounded = episodeFirst > 1.6f && episodeFirst <= 2.2f
		&& episodeSecond > 0 && episodeSecond < 1.6f && episodeHop == 0
		&& episode.reboundSpeedSquared
			<= LandingResponseBudgetSpeedSquared(episode) + 0.0001f;

	LandingResponseState invalid;
	invalid.reboundSpeedSquared = -1.0f;
	float rejected = AuthorizeLandingResponse(invalid, 10.0f, 3.0f);
	bool pass = std::fabs(first - 2.8f) < 0.001f
		&& continuous == 0 && !early && rearmed
		&& weak == 0 && second > 1.54f && second < 1.56f
		&& secondRearm && repeated == 0
		&& third == 0 && budget > 10.23f && budget < 10.25f
		&& !interruptedSettle && settled && cleared
		&& std::fabs(fresh - 2.4f) < 0.001f
		&& timing && settleTiming && episodeBounded && rejected == 0;
	std::printf("landing response %.2f/%.2f/%.2f episode %.2f/%.2f budget %.2f settle %u fresh %.2f %s\n",
		first, second, third, episodeFirst, episodeSecond, budget, settled ? 1 : 0, fresh,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool TumbleDamageGate()
{
	float normalSpeed = LandingCollisionSpeed(23.8f, 1.47f, false);
	float bodySpeed = LandingCollisionSpeed(23.8f, 1.47f, true);
	TumbleDamageState state;
	float first = AuthorizeTumbleDamage(state, 338.5f, 164.0f, 180.0f);
	float weak = AuthorizeTumbleDamage(state, 53.1f, 65.0f, 180.0f);
	float near = AuthorizeTumbleDamage(state, 380.0f, 172.0f, 180.0f);
	float stronger = AuthorizeTumbleDamage(state, 410.0f, 176.0f, 180.0f);
	float capped = AuthorizeTumbleDamage(state, 600.0f, 220.0f, 180.0f);
	float exhausted = AuthorizeTumbleDamage(state, 800.0f, 300.0f, 180.0f);
	TumbleDamageState invalid;
	invalid.spent = -1.0f;
	float rejected = AuthorizeTumbleDamage(invalid, 100.0f, 50.0f, 180.0f);
	bool pass = std::fabs(normalSpeed - 40.46f) < 0.001f
		&& std::fabs(bodySpeed - 27.37f) < 0.001f
		&& std::fabs(first - 164.0f) < 0.001f
		&& weak == 0 && near == 0
		&& std::fabs(stronger - 12.0f) < 0.001f
		&& std::fabs(capped - 4.0f) < 0.001f
		&& exhausted == 0 && std::fabs(state.spent - 180.0f) < 0.001f
		&& rejected == 0;
	std::printf("tumble damage  speed %.1f/%.1f dmg %.0f/%.0f/%.0f/%.0f/%.0f spent %.0f %s\n",
		normalSpeed, bodySpeed, first, weak, near, stronger, capped, state.spent,
		pass ? "PASS" : "FAIL");
	return pass;
}

static AirborneAttitude RunAirborneAttitude(float hz, float duration,
	float pitch, float roll, float pitchRate, float rollRate,
	float horizontalSpeed, float verticalSpeed)
{
	AirborneAttitude state;
	BeginAirborneAttitude(state, pitch, roll, pitchRate, rollRate);
	AirborneAttitudeInput input;
	input.horizontalSpeed = horizontalSpeed;
	input.verticalSpeed = verticalSpeed;
	float frame = 1.0f / hz;
	for (float time = 0; time < duration - 0.000001f; time += frame) {
		input.dt = duration - time < frame ? duration - time : frame;
		if (!AdvanceAirborneAttitude(state, input)) break;
	}
	return state;
}

static AirborneAttitude RunSelfRightingAttitude(float hz, float duration,
	float pitch, float roll, float pitchRate, float rollRate)
{
	AirborneAttitude state;
	BeginAirborneAttitude(state, pitch, roll, pitchRate, rollRate, true);
	AirborneAttitudeInput input;
	input.horizontalSpeed = 6.0f;
	input.verticalSpeed = 3.0f;
	input.mass = 105.0f;
	input.wheelbase = 0.78f;
	input.track = 0.57f;
	input.inertiaScale = 1.40f;
	input.selfRighting = true;
	float frame = 1.0f / hz;
	for (float time = 0; time < duration - 0.000001f; time += frame) {
		input.dt = duration - time < frame ? duration - time : frame;
		if (!AdvanceAirborneAttitude(state, input)) break;
	}
	return state;
}

static bool AirborneAttitudeGate()
{
	const float rates[] = { 30.0f, 60.0f, 75.0f, 120.0f };
	AirborneAttitude reference = RunAirborneAttitude(120.0f, 2.85f,
		-44.2f, -9.0f, 7.4f, -3.0f, 16.0f, -10.0f);
	bool invariant = true;
	for (float rate : rates) {
		AirborneAttitude result = RunAirborneAttitude(rate, 2.85f,
			-44.2f, -9.0f, 7.4f, -3.0f, 16.0f, -10.0f);
		invariant = invariant
			&& std::fabs(result.pitch - reference.pitch) < 0.03f
			&& std::fabs(result.roll - reference.roll) < 0.03f
			&& std::fabs(result.pitchRate - reference.pitchRate) < 0.03f
			&& std::fabs(result.rollRate - reference.rollRate) < 0.03f;
	}
	AirborneAttitude clean = RunAirborneAttitude(75.0f, 0.80f,
		10.0f, 0, 0, 0, 16.0f, 4.0f);
	AirborneAttitude clip = RunAirborneAttitude(75.0f, 1.25f,
		0, 9.0f, 0, 12.0f, 18.0f, 2.0f);
	AirborneAttitude flip = RunAirborneAttitude(75.0f, 2.0f,
		-35.0f, 12.0f, 15.0f, 120.0f, 18.0f, -8.0f);
	AirborneAttitude flipReference = RunAirborneAttitude(120.0f, 2.0f,
		-35.0f, 12.0f, 15.0f, 120.0f, 18.0f, -8.0f);
	bool flipInvariant = true;
	for (float rate : rates) {
		AirborneAttitude result = RunAirborneAttitude(rate, 2.0f,
			-35.0f, 12.0f, 15.0f, 120.0f, 18.0f, -8.0f);
		flipInvariant = flipInvariant
			&& std::fabs(result.pitch - flipReference.pitch) < 0.03f
			&& std::fabs(result.roll - flipReference.roll) < 0.03f
			&& std::fabs(result.pitchRate - flipReference.pitchRate) < 0.03f
			&& std::fabs(result.rollRate - flipReference.rollRate) < 0.03f
			&& result.tumbling;
	}
	bool carry = reference.pitch > -35.0f && reference.roll < -14.0f
		&& std::fabs(reference.rollRate) > 0.5f && !reference.tumbling;
	bool composed = clean.pitch > 8.0f && clean.pitch < 10.0f
		&& std::fabs(clean.roll) < 0.001f && std::fabs(clean.rollRate) < 0.001f
		&& !clean.tumbling;
	bool asymmetric = clip.roll > 15.0f && clip.roll <= 24.0f
		&& std::fabs(clip.rollRate) > 1.0f && !clip.tumbling;
	bool fullRotation = flip.tumbling && flip.roll > 180.0f
		&& flip.rollRate > 80.0f && flip.rollRate <= 120.0f;
	AirborneAttitude hopper = RunSelfRightingAttitude(120.0f, 0.80f,
		45.0f, -20.0f, 58.0f, -30.0f);
	AirborneAttitude hopperLowRate = RunSelfRightingAttitude(30.0f, 0.80f,
		45.0f, -20.0f, 58.0f, -30.0f);
	//the righting is still turning at 0.8s, its rate is held to the limit once it has settled at 1s
	AirborneAttitude hopperSettled = RunSelfRightingAttitude(120.0f, 1.00f,
		45.0f, -20.0f, 58.0f, -30.0f);
	AirborneAttitude hopperFallen;
	BeginAirborneAttitude(hopperFallen, 82.0f, 0, 0, 0, true);
	bool hopperStable = !hopper.tumbling && std::fabs(hopper.pitch) < 22.0f
		&& std::fabs(hopper.roll) < 10.0f && std::fabs(hopperSettled.pitchRate) < 30.0f
		&& std::fabs(hopper.pitch - hopperLowRate.pitch) < 0.05f
		&& std::fabs(hopper.roll - hopperLowRate.roll) < 0.05f
		&& hopperFallen.tumbling;
	bool pass = invariant && flipInvariant && carry && composed && asymmetric
		&& fullRotation && hopperStable;
	std::printf("air attitude   long %.1f/%.1f %.1f/%.1f clean %.1f/%.1f clip %.1f/%.1f flip %.1f/%.1f/%u %s\n",
		reference.pitch, reference.roll, reference.pitchRate, reference.rollRate,
		clean.pitch, clean.roll, clip.roll, clip.rollRate,
		flip.roll, flip.rollRate, flip.tumbling ? 1 : 0, pass ? "PASS" : "FAIL");
	return pass;
}

static bool AirborneContactGateTest()
{
	AirborneAttitude upright;
	upright.pitch = 30.0f;
	upright.roll = 20.0f;
	AirborneContact wheel = EvaluateAirborneContact(upright,
		20.0f, -5.0f, 127.75f, 80.0f, 73.0f, 42.0f);
	AirborneAttitude side;
	side.roll = 85.0f;
	side.tumbling = true;
	AirborneContact sideHit = EvaluateAirborneContact(side,
		70.0f, -10.0f, 127.75f, 80.0f, 73.0f, 42.0f);
	AirborneContact sideFar = EvaluateAirborneContact(side,
		130.0f, -10.0f, 127.75f, 80.0f, 73.0f, 42.0f);
	AirborneAttitude roof;
	roof.pitch = 170.0f;
	roof.tumbling = true;
	AirborneContact roofHit = EvaluateAirborneContact(roof,
		60.0f, -10.0f, 127.75f, 80.0f, 73.0f, 42.0f);
	AirborneAttitude completed;
	completed.pitch = 360.0f;
	completed.tumbling = true;
	AirborneContact completedWheel = EvaluateAirborneContact(completed,
		20.0f, -5.0f, 127.75f, 80.0f, 73.0f, 42.0f);
	AirborneAttitude hopperTilt;
	hopperTilt.pitch = 72.0f;
	AirborneContact normalTilt = EvaluateAirborneContact(hopperTilt,
		30.0f, -5.0f, 27.3f, 27.3f, 20.0f, 28.0f);
	AirborneContact roundedTilt = EvaluateAirborneContact(hopperTilt,
		30.0f, -5.0f, 27.3f, 27.3f, 20.0f, 28.0f, true);
	hopperTilt.pitch = 82.0f;
	AirborneContact roundedFall = EvaluateAirborneContact(hopperTilt,
		30.0f, -5.0f, 27.3f, 27.3f, 20.0f, 28.0f, true);
	bool pass = wheel.wheelEligible && !wheel.chassisContact
		&& !sideHit.wheelEligible && sideHit.chassisContact && !sideHit.inverted
		&& !sideFar.chassisContact
		&& !roofHit.wheelEligible && roofHit.chassisContact && roofHit.inverted
		&& completedWheel.wheelEligible && !completedWheel.chassisContact
		&& sideHit.contactGap > 80.0f && sideHit.contactGap < 81.0f
		&& normalTilt.chassisContact && roundedTilt.wheelEligible
		&& !roundedTilt.chassisContact && roundedFall.chassisContact;
	std::printf("air contact    wheel %u side %u/%.1f far %u roof %u/%u full %u %s\n",
		wheel.wheelEligible ? 1 : 0, sideHit.chassisContact ? 1 : 0,
		sideHit.contactGap, sideFar.chassisContact ? 1 : 0,
		roofHit.chassisContact ? 1 : 0, roofHit.inverted ? 1 : 0,
		completedWheel.wheelEligible ? 1 : 0, pass ? "PASS" : "FAIL");
	return pass;
}

static void RunAirbornePresentationPhase(AirbornePresentation& state, float hz,
	float duration, float verticalSpeed, bool flight)
{
	float frame = 1.0f / hz;
	for (float time = 0; time < duration - 0.000001f; time += frame) {
		float step = duration - time < frame ? duration - time : frame;
		if (!AdvanceAirbornePresentation(state, step, verticalSpeed, flight)) break;
	}
}

static AirbornePresentation RunAirbornePresentation(float hz, bool settle)
{
	const float wheelBias[4] = { 0.8f, -0.35f, 0.25f, -0.70f };
	AirbornePresentation state;
	BeginAirbornePresentation(state, 6.0f, 4.0f, -3.0f, wheelBias);
	RunAirbornePresentationPhase(state, hz, 0.35f, 6.0f, true);
	RunAirbornePresentationPhase(state, hz, 0.25f, 0, true);
	RunAirbornePresentationPhase(state, hz, 0.45f, -7.0f, true);
	if (settle) RunAirbornePresentationPhase(state, hz, 1.25f, 0, false);
	return state;
}

static bool AirbornePresentationGate()
{
	const float rates[] = { 30.0f, 60.0f, 75.0f, 120.0f };
	AirbornePresentation reference = RunAirbornePresentation(120.0f, false);
	bool invariant = true;
	for (float rate : rates) {
		AirbornePresentation result = RunAirbornePresentation(rate, false);
		invariant = invariant
			&& std::fabs(result.cameraLag - reference.cameraLag) < 0.08f
			&& std::fabs(result.heave - reference.heave) < 0.02f
			&& std::fabs(result.pitchJiggle - reference.pitchJiggle) < 0.01f
			&& std::fabs(result.rollJiggle - reference.rollJiggle) < 0.01f;
		for (int w = 0; w < 4; w++)
			invariant = invariant
				&& std::fabs(result.wheelOffset[w] - reference.wheelOffset[w]) < 0.02f;
	}
	const float wheelBias[4] = { 0.8f, -0.35f, 0.25f, -0.70f };
	AirbornePresentation rise;
	BeginAirbornePresentation(rise, 6.0f, 4.0f, -3.0f, wheelBias);
	RunAirbornePresentationPhase(rise, 75.0f, 0.35f, 6.0f, true);
	float wheelMin = rise.wheelOffset[0], wheelMax = rise.wheelOffset[0];
	for (int w = 1; w < 4; w++) {
		if (rise.wheelOffset[w] < wheelMin) wheelMin = rise.wheelOffset[w];
		if (rise.wheelOffset[w] > wheelMax) wheelMax = rise.wheelOffset[w];
	}
	AirbornePresentation settled = RunAirbornePresentation(75.0f, true);
	bool travel = rise.cameraLag > 20.0f && reference.cameraLag < 0;
	bool secondary = std::fabs(rise.heave) > 0.15f
		&& std::fabs(rise.pitchJiggle) > 0.05f
		&& (std::fabs(rise.rollJiggle) > 0.005f
			|| std::fabs(rise.rollJiggleRate) > 0.20f)
		&& wheelMax - wheelMin > 0.15f;
	bool absorbed = std::fabs(settled.cameraLag) < 1.5f
		&& std::fabs(settled.heave) < 0.05f
		&& std::fabs(settled.pitchJiggle) < 0.01f
		&& std::fabs(settled.rollJiggle) < 0.01f;
	bool pass = invariant && travel && secondary && absorbed;
	std::printf("air present    rise %.1f/%.2f/%.2f/%.2f wheels %.2f final %.1f settle %.2f/%.2f %s\n",
		rise.cameraLag, rise.heave, rise.pitchJiggle, rise.rollJiggle,
		wheelMax - wheelMin, reference.cameraLag,
		settled.cameraLag, settled.heave, pass ? "PASS" : "FAIL");
	return pass;
}

struct GroundedPitchResult
{
	GroundedPitchState state;
	float firstCrossing = 0;
	float minimum = 0;
	bool valid = true;
};

static GroundedPitchResult RunGroundedPitch(float hz, float frequency,
	float damping, float duration)
{
	GroundedPitchResult result;
	result.state.angle = 10.0f;
	result.minimum = result.state.angle;
	GroundedPitchInput input;
	input.frequency = frequency;
	input.damping = damping;
	float frame = 1.0f / hz;
	for (float time = 0; time < duration - 0.000001f; time += frame) {
		input.dt = duration - time < frame ? duration - time : frame;
		float previous = result.state.angle;
		if (!AdvanceGroundedPitch(result.state, input)) {
			result.valid = false;
			break;
		}
		if (result.firstCrossing == 0 && previous > 0 && result.state.angle <= 0)
			result.firstCrossing = time + input.dt;
		if (result.state.angle < result.minimum) result.minimum = result.state.angle;
	}
	return result;
}

static bool GroundedPitchGate()
{
	const float legacyFrequency = 2.663f;
	const float legacyDamping = 0.117f;
	const float hotrodFrequency = 0.90f;
	const float hotrodDamping = 0.75f;
	const float hotrodBumpScale = 0.34f;
	GroundedPitchResult legacy = RunGroundedPitch(120, legacyFrequency,
		legacyDamping, 2.0f);
	GroundedPitchResult reference = RunGroundedPitch(120, hotrodFrequency,
		hotrodDamping, 2.0f);
	bool invariant = true;
	const float rates[] = { 30.0f, 60.0f, 75.0f, 120.0f };
	for (float rate : rates) {
		GroundedPitchResult result = RunGroundedPitch(rate, hotrodFrequency,
			hotrodDamping, 2.0f);
		invariant = invariant && result.valid
			&& std::fabs(result.state.angle - reference.state.angle) < 0.01f
			&& std::fabs(result.state.rate - reference.state.rate) < 0.05f
			&& std::fabs(result.firstCrossing - reference.firstCrossing) < 0.04f;
	}
	GroundedPitchState invalid;
	GroundedPitchInput bad;
	bool rejectsBadStep = !AdvanceGroundedPitch(invalid, bad);
	float wheelbase = (106.18f + 72.18f) / 70.0f;
	float oldSteer = SpeedSensitiveSteeringLimit(15.0f, wheelbase, 0.72f, 24.0f, 1.5f);
	float hotrodSteer = SpeedSensitiveSteeringLimit(15.0f, wheelbase, 0.48f, 24.0f, 1.5f);
	bool response = legacy.valid && reference.valid
		&& legacy.firstCrossing > 0 && reference.firstCrossing > legacy.firstCrossing * 2.8f
		&& reference.minimum > -0.35f
		&& std::fabs(reference.state.angle) < 0.02f
		&& std::fabs(reference.state.rate) < 0.15f;
	bool profile = hotrodBumpScale > 0.33f && hotrodBumpScale < 0.35f
		&& hotrodSteer < oldSteer * 0.86f;
	bool pass = invariant && response && profile && rejectsBadStep;
	std::printf("ground pitch   cross %.3f->%.3f rebound %.3f settle %.3f/%.3f steer %.2f->%.2f %s\n",
		legacy.firstCrossing, reference.firstCrossing, reference.minimum,
		reference.state.angle, reference.state.rate, oldSteer, hotrodSteer,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool MeasuredGroundLiftGate()
{
	const float clearance[4] = { 4.0f, -59.3f, -12.0f, 1.0f };
	const bool all[4] = { true, true, true, true };
	const bool partial[4] = { true, false, true, false };
	float lift = MeasuredGroundLift(clearance, all, 4, 85.0f);
	float capped = MeasuredGroundLift(clearance, all, 4, 45.0f);
	float available = MeasuredGroundLift(clearance, partial, 4, 85.0f);
	float invalid = MeasuredGroundLift(nullptr, all, 4, 85.0f);
	bool pass = std::fabs(lift - 59.3f) < 0.001f
		&& std::fabs(capped - 45.0f) < 0.001f
		&& std::fabs(available - 12.0f) < 0.001f
		&& invalid == 0;
	std::printf("ground lift    full %.1f cap %.1f partial %.1f invalid %.1f %s\n",
		lift, capped, available, invalid, pass ? "PASS" : "FAIL");
	return pass;
}

static bool RecoveryGroundGate()
{
	RecoveryGroundFit flatFit, planeFit, moderateFit, fallbackFit, strictFit,
		steepFit, twistFit, centreFit;
	const float flat[5] = { 120, 120, 120, 120, 120 };
	const float plane[5] = { 124, 122, 118, 116, 119.4f };
	const float moderate[5] = { 138, 131, 114, 107, 120 };
	const float fallback[5] = { 144.3f, 144.3f, 103.8f, 103.8f, 120 };
	const float steep[5] = { 142, 142, 98, 98, 120 };
	const float twist[5] = { 130, 110, 110, 130, 120 };
	const float centreRock[5] = { 120, 120, 120, 120, 132 };
	bool flatOk = FitRecoveryGround(flat, 120, 80, 70, 0.07f, 6.0f, flatFit);
	bool planeOk = FitRecoveryGround(plane, 120, 80, 70, 0.07f, 6.0f, planeFit);
	bool moderateOk = FitRecoveryGround(moderate, 120, 80, 70, 0.14f, 10.0f, moderateFit);
	bool fallbackOk = FitRecoveryGround(fallback, 120, 80, 70, 0.24f, 18.0f, fallbackFit);
	bool fallbackStrict = FitRecoveryGround(fallback, 120, 80, 70, 0.14f, 10.0f, strictFit);
	bool steepOk = FitRecoveryGround(steep, 120, 80, 70, 0.07f, 6.0f, steepFit);
	bool twistOk = FitRecoveryGround(twist, 120, 80, 70, 0.07f, 6.0f, twistFit);
	bool centreOk = FitRecoveryGround(centreRock, 120, 80, 70, 0.07f, 6.0f, centreFit);
	RecoveryGroundFit invalidFit;
	bool invalid = FitRecoveryGround(nullptr, 120, 80, 70, 0.07f, 6.0f, invalidFit);
	bool pass = flatOk && planeOk && moderateOk && fallbackOk && !fallbackStrict
		&& !steepOk && !twistOk && !centreOk && !invalid
		&& std::fabs(flatFit.height - 120.0f) < 0.001f
		&& std::fabs(flatFit.maximum - 120.0f) < 0.001f
		&& std::fabs(flatFit.pitch) < 0.001f
		&& std::fabs(flatFit.roll) < 0.001f
		&& planeFit.pitch > 0 && planeFit.roll > 0
		&& planeFit.roughness < 0.001f
		&& twistFit.roughness > 6.0f
		&& centreFit.roughness > 6.0f;
	std::printf("recovery ground flat %.3f/%.3f rough %.1f plane %.3f/%.3f moderate %.3f fallback %.3f steep %.3f twist %.1f centre %.1f %s\n",
		flatFit.pitch, flatFit.roll, flatFit.roughness,
		planeFit.pitch, planeFit.roll, moderateFit.pitch, fallbackFit.pitch, steepFit.pitch,
		twistFit.roughness, centreFit.roughness, pass ? "PASS" : "FAIL");
	return pass;
}

static bool TandemBogieGate()
{
	float both = 0, first = 0, second = 0, miss = 0, invalid = 0;
	bool bothOk = TandemBogieHeight(true, 110.0f, true, 130.0f, both);
	bool firstOk = TandemBogieHeight(true, 118.0f, false, 0, first);
	bool secondOk = TandemBogieHeight(false, 0, true, 122.0f, second);
	bool missOk = TandemBogieHeight(false, 0, false, 0, miss);
	bool invalidOk = TandemBogieHeight(true, std::numeric_limits<float>::quiet_NaN(),
		true, 125.0f, invalid);
	bool pass = bothOk && std::fabs(both - 120.0f) < 0.001f
		&& firstOk && std::fabs(first - 118.0f) < 0.001f
		&& secondOk && std::fabs(second - 122.0f) < 0.001f
		&& !missOk && invalidOk && std::fabs(invalid - 125.0f) < 0.001f;
	std::printf("tandem bogie %.1f/%.1f/%.1f invalid %.1f %s\n",
		both, first, second, invalid, pass ? "PASS" : "FAIL");
	return pass;
}

static bool SupportHullGate()
{
	const SupportPoint body[2] = {
		{ 0, 0, 17.0f },
		{ 0, 0, 145.0f }
	};
	SupportPose inverted;
	inverted.rotation[4] = -1;
	inverted.rotation[8] = -1;
	inverted.worldZ = 37.0f;
	float roof = SupportHullClearance(body, 2, inverted);
	const SupportPoint nose[1] = { { 10.0f, 0, 0 } };
	SupportPose slope;
	slope.groundSlopeX = 0.5f;
	float plane = SupportHullClearance(nose, 1, slope);
	SupportPose scaled;
	scaled.scale = 2.0f;
	scaled.worldZ = 10.0f;
	float scale = SupportHullClearance(nose, 1, scaled);
	float invalid = SupportHullClearance(nullptr, 1, slope);
	bool pass = std::fabs(roof + 108.0f) < 0.001f
		&& std::fabs(plane + 5.0f) < 0.001f
		&& std::fabs(scale - 10.0f) < 0.001f
		&& invalid == 1000.0f;
	std::printf("support hull   roof %.1f plane %.1f scale %.1f invalid %.0f %s\n",
		roof, plane, scale, invalid, pass ? "PASS" : "FAIL");
	return pass;
}

static bool RolloverRecoveryGate()
{
	bool chosen = ChooseRolloverRecovery(0.31f, 0.72f);
	bool declined = ChooseRolloverRecovery(0.84f, 0.72f);
	bool invalid = ChooseRolloverRecovery(1.0f, 0.72f);
	bool ready = RolloverRecoveryReady(1.35f, 1.2f, 0.4f, 3.0f,
		3, 1.35f, false, false);
	bool moving = RolloverRecoveryReady(2.0f, 3.0f, 0.4f, 0,
		4, 1.35f, false, false);
	bool partial = RolloverRecoveryReady(2.0f, 0, 0, 0,
		2, 1.35f, false, false);
	bool landing = RolloverRecoveryReady(2.0f, 0, 0, 0,
		4, 1.35f, false, true);
	float side = RolloverRecoveryTarget(98.0f, 0);
	float roofPositive = RolloverRecoveryTarget(180.0f, 0);
	float roofNegative = RolloverRecoveryTarget(-180.0f, 0);
	float carriedPositive = RolloverRecoveryTarget(175.0f, 8.0f);
	float carriedNegative = RolloverRecoveryTarget(175.0f, -8.0f);
	float carriedAcrossZero = RolloverRecoveryTarget(-175.0f, 8.0f);
	float carriedBelowZero = RolloverRecoveryTarget(-175.0f, -8.0f);
	float finalRoll[3] = {}, finalRate[3] = {}, completion[3] = {};
	const float frameRates[3] = { 30.0f, 75.0f, 120.0f };
	bool advanced = true;
	for (int i = 0; i < 3; i++) {
		float roll = 180.0f, rate = 6.0f;
		float frame = 1.0f / frameRates[i];
		for (float time = 0; time < 6.0f - 0.000001f; time += frame) {
			float step = 6.0f - time < frame ? 6.0f - time : frame;
			if (!AdvanceRolloverRecovery(roll, rate, 360.0f, step)) {
				advanced = false;
				break;
			}
			if (roll == 360.0f && rate == 0) {
				completion[i] = time + step;
				break;
			}
		}
		finalRoll[i] = roll;
		finalRate[i] = rate;
	}
	bool pass = chosen && !declined && !invalid && ready
		&& !moving && !partial && !landing
		&& side == 0 && roofPositive == 360.0f
		&& roofNegative == -360.0f
		&& carriedPositive == 360.0f && carriedNegative == 0
		&& carriedAcrossZero == 0 && carriedBelowZero == -360.0f
		&& std::fabs(carriedPositive - 175.0f) <= 210.0f
		&& std::fabs(carriedNegative - 175.0f) <= 210.0f
		&& std::fabs(carriedAcrossZero + 175.0f) <= 210.0f
		&& std::fabs(carriedBelowZero + 175.0f) <= 210.0f
		&& advanced
		&& std::fabs(finalRoll[0] - finalRoll[1]) < 0.05f
		&& std::fabs(finalRoll[1] - finalRoll[2]) < 0.05f
		&& std::fabs(finalRate[0] - finalRate[1]) < 0.05f
		&& std::fabs(finalRate[1] - finalRate[2]) < 0.05f
		&& completion[0] >= 2.3f && completion[0] <= 2.5f
		&& completion[1] >= 2.3f && completion[1] <= 2.5f
		&& completion[2] >= 2.3f && completion[2] <= 2.5f
		&& std::fabs(completion[0] - completion[1]) < 0.05f
		&& std::fabs(completion[1] - completion[2]) < 0.05f
		&& finalRoll[1] == 360.0f && finalRate[1] == 0;
	std::printf("roll recovery  choose %u/%u ready %u target %.0f/%.0f carry %.0f/%.0f/%.0f/%.0f time %.2f/%.2f/%.2f end %.1f/%.2f %s\n",
		chosen ? 1 : 0, declined ? 1 : 0, ready ? 1 : 0,
		roofPositive, roofNegative, carriedPositive, carriedNegative,
		carriedAcrossZero, carriedBelowZero,
		completion[0], completion[1], completion[2],
		finalRoll[1], finalRate[1], pass ? "PASS" : "FAIL");
	return pass;
}

struct SteeringResponseResult
{
	float yaw = 0;
	float speed = 0;
	float side = 0;
	float releaseSide = 0;
	float releaseYaw = 0;
	float maxRearSlip = 0;
	float saturationTime = 0;
	float maxUtil = 0;
	std::uint32_t bad = 0;
};

struct SlideRecoveryResult
{
	float halfSide = 0;
	float halfYaw = 0;
	float finalForward = 0;
	float finalSide = 0;
	float finalYaw = 0;
	float maxSide = 0;
	float maxYaw = 0;
	float correctiveTime = 0;
	std::uint32_t bad = 0;
};

static constexpr float kBuggyCornerStiffnessF = 45000.0f;
static constexpr float kBuggyCornerStiffnessR = 65000.0f;
static constexpr float kBuggySteerLowG = 0.66f;
static constexpr float kBuggySteerHighG = 0.78f;

static SteeringResponseResult RunSteeringResponse(int hz, bool expanded)
{
	Parameters p = HotrodProfile(true);
	State state;
	Reset(state, p);
	state.forward = 20.0f;
	FrameInput input;
	input.prescribedLongitudinal = true;
	input.integrate = true;
	SetSupport(input, true);
	float steer = 0;
	float time = 0;
	float frame = 1.0f / hz;
	SteeringResponseResult result;
	while (time < 2.0f - 0.000001f) {
		input.dt = 2.0f - time < frame ? 2.0f - time : frame;
		SteeringEnvelope envelope = ResolveSteeringEnvelope(std::fabs(state.forward),
			0.48f, expanded ? 0.72f : 0.48f, 8.0f, 25.0f,
			expanded ? 0.18f : 1.0f);
		float limit = SpeedSensitiveSteeringLimit(std::fabs(state.forward),
			p.frontDistance + p.rearDistance, envelope.lateralG, 24.0f, 1.5f);
		steer = AdvanceDigitalSteering(steer, 1.0f,
			42.48f * envelope.inputRateScale, 83.78f, input.dt, limit);
		if (steer > limit) steer = limit;
		input.steering = steer * 0.0174532925f;
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		for (int w = 0; w < kPatchCount; w++)
			if (state.patch[w].utilization > result.maxUtil)
				result.maxUtil = state.patch[w].utilization;
		time += input.dt;
	}
	result.yaw = state.yawRate;
	result.speed = std::sqrt(state.forward * state.forward + state.left * state.left);
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.powerCount + state.lateralSignCount;
	return result;
}

static SteeringResponseResult RunBuggyCorner(int hz, bool balanced, bool soft = false)
{
	Parameters p = BuggyProfile(true);
	if (balanced) {
		p.cornerStiffnessF = kBuggyCornerStiffnessF;
		p.cornerStiffnessR = kBuggyCornerStiffnessR;
	}
	State state;
	Reset(state, p);
	SeedSpeed(state, p, 16.0f, 2);
	FrameInput input;
	input.drivetrain = true;
	input.integrate = true;
	input.engineOn = true;
	SetSupport(input, true);
	for (int w = 0; w < kPatchCount; w++)
		input.surfaceFriction[w] = soft
			? (balanced ? 1.10f : 0.90f)
			: (balanced ? 1.08f : 1.00f);
	float steer = 0;
	float time = 0;
	float frame = 1.0f / hz;
	SteeringResponseResult result;
	while (time < 4.0f - 0.000001f) {
		input.dt = 4.0f - time < frame ? 4.0f - time : frame;
		bool held = time < 2.0f;
		SteeringEnvelope envelope = ResolveSteeringEnvelope(std::fabs(state.forward),
			balanced ? kBuggySteerLowG : 0.72f,
			balanced ? kBuggySteerHighG : 0.85f,
			8.0f, 25.0f, balanced ? 0.16f : 0.22f);
		float limit = SpeedSensitiveSteeringLimit(std::fabs(state.forward),
			p.frontDistance + p.rearDistance, envelope.lateralG, 24.0f, 1.5f);
		steer = AdvanceDigitalSteering(steer, held ? 1.0f : 0.0f,
			42.48f * envelope.inputRateScale, 83.78f, input.dt, limit);
		if (steer > limit) steer = limit;
		input.steering = steer * 0.0174532925f;
		input.throttle = 1.0f;
		input.driveDirection = 1.0f;
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		float rearSlip = std::fabs(state.patch[2].slipRatio);
		if (std::fabs(state.patch[3].slipRatio) > rearSlip)
			rearSlip = std::fabs(state.patch[3].slipRatio);
		if (rearSlip > result.maxRearSlip) result.maxRearSlip = rearSlip;
		bool saturated = true;
		for (int w = 0; w < kPatchCount; w++) {
			if (state.patch[w].utilization > result.maxUtil)
				result.maxUtil = state.patch[w].utilization;
			if (state.patch[w].utilization < 0.98f) saturated = false;
		}
		if (saturated) result.saturationTime += input.dt;
		time += input.dt;
		if (held && time >= 2.0f) {
			result.releaseSide = std::fabs(state.left);
			result.releaseYaw = std::fabs(state.yawRate);
		}
	}
	result.yaw = state.yawRate;
	result.speed = std::sqrt(state.forward * state.forward + state.left * state.left);
	result.side = std::fabs(state.left);
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.powerCount + state.lateralSignCount;
	return result;
}

static SlideRecoveryResult RunBuggySlideRecovery(int hz, bool balanced)
{
	Parameters p = BuggyProfile(true);
	if (balanced) {
		p.cornerStiffnessF = kBuggyCornerStiffnessF;
		p.cornerStiffnessR = kBuggyCornerStiffnessR;
	}
	State state;
	Reset(state, p);
	SeedSpeed(state, p, 15.2f, 2);
	state.left = -2.8f;
	state.yawRate = 0.78f;
	state.loadAccelLat = 9.0f;
	state.contactAccelerationLat = 9.0f;
	for (int w = 0; w < kPatchCount; w++) state.patch[w].relaxedLat = 1.0f;
	FrameInput input;
	input.drivetrain = true;
	input.integrate = true;
	input.engineOn = true;
	input.throttle = 1.0f;
	input.driveDirection = 1.0f;
	SetSupport(input, true);
	for (int w = 0; w < kPatchCount; w++) input.surfaceFriction[w] = 1.04f;
	float time = 0;
	float frame = 1.0f / hz;
	SlideRecoveryResult result;
	while (time < 1.5f - 0.000001f) {
		input.dt = 1.5f - time < frame ? 1.5f - time : frame;
		bool committed = time < 0.25f;
		bool countersteer = time >= 0.25f && time < 1.0f
			&& state.yawRate > 0.15f;
		input.steering = (committed ? 4.6f : (countersteer ? -4.9f : 0))
			* 0.0174532925f;
		input.throttle = time < 1.0f ? 1.0f : 0;
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		float side = std::fabs(state.left);
		float yaw = std::fabs(state.yawRate);
		if (side > result.maxSide) result.maxSide = side;
		if (yaw > result.maxYaw) result.maxYaw = yaw;
		time += input.dt;
		if (result.correctiveTime == 0 && yaw < 0.25f)
			result.correctiveTime = time;
		if (time >= 0.5f && result.halfSide == 0) {
			result.halfSide = side;
			result.halfYaw = yaw;
		}
	}
	result.finalForward = state.forward;
	result.finalSide = std::fabs(state.left);
	result.finalYaw = std::fabs(state.yawRate);
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.powerCount + state.lateralSignCount;
	return result;
}

static bool SteeringInputGate()
{
	float low = SpeedSensitiveSteeringLimit(0, 3.0f, 0.72f, 24, 1.5f);
	float city = SpeedSensitiveSteeringLimit(10, 3.0f, 0.72f, 24, 1.5f);
	float mid = SpeedSensitiveSteeringLimit(15, 3.0f, 0.72f, 24, 1.5f);
	float high = SpeedSensitiveSteeringLimit(25, 3.0f, 0.72f, 24, 1.5f);
	float reversal = AdvanceDigitalSteering(10.0f, -1.0f, 42.48f, 83.78f, 0.1f, 24.0f);
	float returned = AdvanceDigitalSteering(5.0f, 0, 42.48f, 83.78f, 0.1f, 24.0f);
	const float hotrodWheelbase = (106.18f + 72.18f) / 70.0f;
	const float speeds[4] = { 10.0f, 15.0f, 20.0f, 25.0f };
	const float expectedYaw[4] = { 0.876f, 0.937f, 1.014f, 1.049f };
	const float expectedHotrodRack[4] = { 13.488f, 9.694f, 7.892f, 6.545f };
	float yaw[4] = {}, rate[4] = {}, hotrodRack[4] = {};
	bool envelope = true;
	for (int i = 0; i < 4; i++) {
		SteeringEnvelope resolved = ResolveSteeringEnvelope(speeds[i], 0.48f,
			0.72f, 8.0f, 25.0f, 0.18f);
		float angle = SpeedSensitiveSteeringLimit(speeds[i], hotrodWheelbase,
			resolved.lateralG, 24.0f, 1.5f);
		yaw[i] = speeds[i] * std::tan(angle * 0.0174532925f) / hotrodWheelbase;
		rate[i] = 42.48f * resolved.inputRateScale;
		envelope = envelope && std::fabs(yaw[i] - expectedYaw[i]) < 0.002f;
		SteeringEnvelope production = ResolveSteeringEnvelope(speeds[i],
			0.48f * 1.15f, 0.72f * 1.15f, 8.0f, 25.0f, 0.18f);
		hotrodRack[i] = SpeedSensitiveSteeringLimit(speeds[i], hotrodWheelbase,
			production.lateralG, 24.0f, 1.5f);
		envelope = envelope
			&& std::fabs(hotrodRack[i] - expectedHotrodRack[i]) < 0.002f;
	}
	SteeringEnvelope invalidRange = ResolveSteeringEnvelope(20.0f, 0.48f,
		0.72f, 25.0f, 8.0f, 0.18f);
	SteeringResponseResult physical = RunSteeringResponse(75, false);
	SteeringResponseResult response[3] = {
		RunSteeringResponse(30, true), RunSteeringResponse(75, true),
		RunSteeringResponse(120, true)
	};
	SteeringResponseResult buggyOld = RunBuggyCorner(75, false);
	SteeringResponseResult buggy[3] = {
		RunBuggyCorner(30, true), RunBuggyCorner(75, true),
		RunBuggyCorner(120, true)
	};
	SteeringResponseResult buggySoftOld = RunBuggyCorner(75, false, true);
	SteeringResponseResult buggySoft[3] = {
		RunBuggyCorner(30, true, true), RunBuggyCorner(75, true, true),
		RunBuggyCorner(120, true, true)
	};
	SlideRecoveryResult recoveryOld[3] = {
		RunBuggySlideRecovery(30, false), RunBuggySlideRecovery(75, false),
		RunBuggySlideRecovery(120, false)
	};
	SlideRecoveryResult recovery[3] = {
		RunBuggySlideRecovery(30, true), RunBuggySlideRecovery(75, true),
		RunBuggySlideRecovery(120, true)
	};
	bool recoveryRates = true;
	for (int i = 0; i < 3; i++) {
		recoveryRates = recoveryRates && recoveryOld[i].bad == 0
			&& recovery[i].bad == 0
			&& recovery[i].finalSide < recoveryOld[i].finalSide * 0.50f
			&& recovery[i].finalYaw < recoveryOld[i].finalYaw * 0.60f
			&& recovery[i].finalForward > recoveryOld[i].finalForward - 0.50f;
	}
	bool buggyPass = buggyOld.bad == 0 && buggy[0].bad == 0
		&& buggy[1].bad == 0 && buggy[2].bad == 0
		&& buggy[1].releaseSide < 2.60f && buggy[1].side < 0.10f
		&& buggy[1].saturationTime < 1.0f && buggy[1].maxRearSlip < 0.35f
		&& buggy[1].releaseYaw > 0.50f
		&& Near(buggy[0].releaseSide, buggy[1].releaseSide, 0.08f)
		&& Near(buggy[2].releaseSide, buggy[1].releaseSide, 0.08f)
		&& std::fabs(buggy[0].side - buggy[1].side) < 0.08f
		&& std::fabs(buggy[2].side - buggy[1].side) < 0.08f;
	bool buggySoftPass = buggySoftOld.bad == 0 && buggySoft[0].bad == 0
		&& buggySoft[1].bad == 0 && buggySoft[2].bad == 0
		&& buggySoft[1].releaseSide < 2.50f && buggySoft[1].side < 0.10f
		&& buggySoft[1].saturationTime < 1.0f
		&& buggySoft[1].maxRearSlip < 0.35f
		&& buggySoft[1].releaseYaw > 0.50f
		&& Near(buggySoft[0].releaseSide, buggySoft[1].releaseSide, 0.04f)
		&& Near(buggySoft[2].releaseSide, buggySoft[1].releaseSide, 0.04f)
		&& std::fabs(buggySoft[0].side - buggySoft[1].side) < 0.04f
		&& std::fabs(buggySoft[2].side - buggySoft[1].side) < 0.04f;
	bool recoveryPass = recoveryRates && recoveryOld[1].correctiveTime == 0
		&& recovery[1].correctiveTime > 1.30f
		&& recovery[1].correctiveTime < 1.50f
		&& recovery[1].finalSide < recoveryOld[1].finalSide * 0.40f
		&& recovery[1].finalYaw < recoveryOld[1].finalYaw * 0.45f
		&& recovery[1].halfSide < recoveryOld[1].halfSide;
	bool pass = std::fabs(low - 24.0f) < 0.0001f
		&& city > 16.5f && city < 16.7f
		&& mid > 10.9f && mid < 11.1f
		&& high > 6.5f && high < 6.7f
		&& std::fabs(city * 10.0f - mid * 15.0f) < 0.01f
		&& std::fabs(city * 10.0f - high * 25.0f) < 0.01f
		&& reversal > 1.6f && reversal < 1.7f && returned == 0
		&& envelope && rate[0] > rate[1] && rate[1] > rate[2] && rate[2] > rate[3]
		&& invalidRange.blend == 0 && invalidRange.lateralG == 0.48f
		&& invalidRange.inputRateScale == 1.0f
		&& physical.bad == 0 && response[0].bad == 0
		&& response[1].bad == 0 && response[2].bad == 0
		&& std::fabs(response[1].yaw) < 0.90f
		&& std::fabs(response[1].yaw) > 0.55f
		&& Near(response[0].yaw, response[1].yaw, 0.03f)
		&& Near(response[2].yaw, response[1].yaw, 0.03f)
		&& response[0].maxUtil <= 1.0001f && response[1].maxUtil <= 1.0001f
		&& response[2].maxUtil <= 1.0001f
		&& buggyPass && buggySoftPass && recoveryPass;
	std::printf("steering input  limit %.1f/%.1f/%.1f/%.1f reversal %.2f yaw %.3f/%.3f/%.3f/%.3f rate %.1f/%.1f/%.1f/%.1f turn %.3f->%.3f %.3f/%.3f speed %.2f use %.2f %s\n",
		low, city, mid, high, reversal, yaw[0], yaw[1], yaw[2], yaw[3],
		rate[0], rate[1], rate[2], rate[3], physical.yaw, response[1].yaw,
		response[0].yaw, response[2].yaw, response[1].speed,
		response[1].maxUtil, pass ? "PASS" : "FAIL");
	std::printf("buggy gates    hard %u soft %u recovery %u\n",
		buggyPass ? 1 : 0, buggySoftPass ? 1 : 0, recoveryPass ? 1 : 0);
	std::printf("hotrod rack     %.1f/%.1f/%.1f/%.1f deg at 10/15/20/25 m/s\n",
		hotrodRack[0], hotrodRack[1], hotrodRack[2], hotrodRack[3]);
	std::printf("buggy hard     old/new release %.2f/%.2f yaw %.2f side %.2f/%.2f sat %.2f/%.2f slip %.2f/%.2f rates %.2f/%.2f %.2f/%.2f bad %u/%u/%u\n",
		buggyOld.releaseSide, buggy[1].releaseSide, buggy[1].releaseYaw,
		buggyOld.side, buggy[1].side,
		buggyOld.saturationTime, buggy[1].saturationTime,
		buggyOld.maxRearSlip, buggy[1].maxRearSlip,
		buggy[0].releaseSide, buggy[2].releaseSide, buggy[0].side, buggy[2].side,
		buggy[0].bad, buggy[1].bad, buggy[2].bad);
	std::printf("buggy soft     old/new release %.2f/%.2f yaw %.2f side %.2f/%.2f sat %.2f/%.2f slip %.2f/%.2f rates %.2f/%.2f %.2f/%.2f bad %u/%u/%u\n",
		buggySoftOld.releaseSide, buggySoft[1].releaseSide,
		buggySoft[1].releaseYaw, buggySoftOld.side, buggySoft[1].side,
		buggySoftOld.saturationTime, buggySoft[1].saturationTime,
		buggySoftOld.maxRearSlip, buggySoft[1].maxRearSlip,
		buggySoft[0].releaseSide, buggySoft[2].releaseSide,
		buggySoft[0].side, buggySoft[2].side,
		buggySoft[0].bad, buggySoft[1].bad, buggySoft[2].bad);
	std::printf("buggy recovery old/new half %.2f/%.2f yaw %.2f/%.2f final %.2f/%.2f yaw %.2f/%.2f correct %.2f rates %.2f/%.2f %.2f/%.2f\n",
		recoveryOld[1].halfSide, recovery[1].halfSide, recoveryOld[1].halfYaw,
		recovery[1].halfYaw, recoveryOld[1].finalSide, recovery[1].finalSide,
		recoveryOld[1].finalYaw, recovery[1].finalYaw, recovery[1].correctiveTime,
		recovery[0].finalSide, recovery[2].finalSide,
		recovery[0].finalYaw, recovery[2].finalYaw);
	return pass;
}

static bool WallPairGate()
{
	bool face = IsCoherentWallPair(62.0f, 65.0f, 108.0f, 140.4f, 42.0f);
	bool ramp = IsCoherentWallPair(38.0f, 130.0f, 108.0f, 140.4f, 42.0f);
	bool lowOnly = IsCoherentWallPair(55.0f, 4096.0f, 108.0f, 140.4f, 42.0f);
	bool highOnly = IsCoherentWallPair(4096.0f, 55.0f, 108.0f, 140.4f, 42.0f);
	bool pass = face && !ramp && !lowOnly && !highOnly;
	std::printf("wall pair face/ramp/low/high %u/%u/%u/%u %s\n",
		face ? 1 : 0, ramp ? 1 : 0, lowOnly ? 1 : 0, highOnly ? 1 : 0,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool WallEnvelopeGate()
{
	float clear[5] = { 4096, 4096, 4096, 4096, 4096 };
	float faceLow[5] = { 70, 68, 65, 67, 69 };
	float faceHigh[5] = { 72, 70, 66, 68, 71 };
	float edgeLow[5] = { 4096, 4096, 4096, 4096, 54 };
	float edgeHigh[5] = { 4096, 4096, 4096, 4096, 57 };
	float rampLow[5] = { 4096, 4096, 38, 4096, 4096 };
	float rampHigh[5] = { 4096, 4096, 72, 4096, 4096 };
	WallEnvelope none = ResolveWallEnvelope(clear, clear, 5, 108, 140.4f, 20);
	WallEnvelope face = ResolveWallEnvelope(faceLow, faceHigh, 5, 108, 140.4f, 20);
	WallEnvelope edge = ResolveWallEnvelope(edgeLow, edgeHigh, 5, 108, 140.4f, 20);
	WallEnvelope ramp = ResolveWallEnvelope(rampLow, rampHigh, 5, 108, 140.4f, 20);
	WallEnvelope invalid = ResolveWallEnvelope(faceLow, faceHigh, 4, 108, 140.4f, 20);
	bool pass = !none.blocked && !none.stacked
		&& face.blocked && face.center && face.left && face.right
		&& Near(face.centerDistance, 65, 0.001f)
		&& Near(face.leftDistance, 67, 0.001f)
		&& Near(face.rightDistance, 68, 0.001f)
		&& edge.blocked && edge.left && !edge.center && !edge.right
		&& Near(edge.leftDistance, 54, 0.001f)
		&& !ramp.blocked && ramp.stacked && !invalid.blocked;
	std::printf("wall envelope clear/face/edge/ramp %u/%u/%u/%u %s\n",
		none.blocked ? 1 : 0, face.blocked ? 1 : 0, edge.blocked ? 1 : 0,
		ramp.blocked ? 1 : 0, pass ? "PASS" : "FAIL");
	return pass;
}

static bool PlanarImpactGate()
{
	PlanarImpact head = ResolvePlanarImpact(20.0f, 0, 1.0f, 0,
		0.06f, 0.72f, 1.0f);
	PlanarImpact glance = ResolvePlanarImpact(20.0f, 8.0f, 1.0f, 0,
		0.06f, 0.72f, 1.0f);
	PlanarImpact reverse = ResolvePlanarImpact(-12.0f, 0, 1.0f, 0,
		0.06f, 0.72f, 1.0f);
	PlanarImpact invalid = ResolvePlanarImpact(12.0f, 0, 0, 0,
		0.06f, 0.72f, 1.0f);
	float before = 20.0f * 20.0f + 8.0f * 8.0f;
	float after = glance.velocityX * glance.velocityX
		+ glance.velocityY * glance.velocityY;
	bool pass = head.valid && Near(head.velocityX, -1.0f, 0.001f)
		&& head.velocityY == 0 && head.rebound == 1.0f
		&& glance.valid && Near(glance.velocityX, -1.0f, 0.001f)
		&& Near(glance.velocityY, 5.76f, 0.001f) && after < before * 0.10f
		&& reverse.valid && Near(reverse.velocityX, 0.72f, 0.001f)
		&& !invalid.valid;
	std::printf("planar impact  head %.2f glance %.2f/%.2f reverse %.2f energy %.1f/%.1f %s\n",
		head.velocityX, glance.velocityX, glance.velocityY, reverse.velocityX,
		before, after, pass ? "PASS" : "FAIL");
	return pass;
}

static bool PlanarBodyImpactGate()
{
	float mass = 1200.0f, inertia = 1900.0f;
	//head-on with a centred contact: no yaw, direction conserved, rebound capped
	PlanarBodyImpact head = ResolvePlanarBodyImpact(0, 15.0f, 0, 0, 1.9f,
		mass, inertia, 0, -1.0f, 0.06f, 0.45f, 1.0f);
	bool headOk = head.valid && head.yawRateDelta == 0
		&& Near(head.velocityX, 0, 0.0001f)
		&& Near(head.velocityY, -0.9f, 0.001f)
		&& Near(head.incomingNormal, 15.0f, 0.001f);
	//front-left contact torques the nose toward the contact side (ccw here)
	PlanarBodyImpact corner = ResolvePlanarBodyImpact(0, 15.0f, 0, -0.9f, 1.9f,
		mass, inertia, 0, -1.0f, 0.06f, 0.45f, 1.0f);
	bool cornerOk = corner.valid && corner.yawRateDelta > 0.5f;
	//mirrored oblique scrapes produce equal and opposite yaw
	PlanarBodyImpact left = ResolvePlanarBodyImpact(-4.0f, 14.0f, 0, 0.9f, 1.9f,
		mass, inertia, -0.25f, -1.0f, 0.06f, 0.45f, 1.0f);
	PlanarBodyImpact right = ResolvePlanarBodyImpact(4.0f, 14.0f, 0, -0.9f, 1.9f,
		mass, inertia, 0.25f, -1.0f, 0.06f, 0.45f, 1.0f);
	bool mirrorOk = left.valid && right.valid
		&& Near(left.yawRateDelta, -right.yawRateDelta, 0.001f)
		&& Near(left.velocityX, -right.velocityX, 0.001f)
		&& Near(left.velocityY, right.velocityY, 0.001f);
	//coulomb clamp: zero friction leaves tangential motion, high friction stops it
	PlanarBodyImpact slick = ResolvePlanarBodyImpact(6.0f, 10.0f, 0, 0, 0,
		mass, inertia, 0, -1.0f, 0.06f, 0, 1.0f);
	PlanarBodyImpact grippy = ResolvePlanarBodyImpact(6.0f, 10.0f, 0, 0, 0,
		mass, inertia, 0, -1.0f, 0.06f, 10.0f, 1.0f);
	PlanarBodyImpact mid = ResolvePlanarBodyImpact(6.0f, 10.0f, 0, 0, 0,
		mass, inertia, 0, -1.0f, 0.06f, 0.45f, 1.0f);
	bool frictionOk = slick.valid && Near(slick.velocityX, 6.0f, 0.001f)
		&& grippy.valid && Near(grippy.velocityX, 0, 0.001f)
		&& mid.valid && mid.velocityX > 0.5f && mid.velocityX < 5.5f;
	//longer arm, more rotation; impulse never adds energy
	PlanarBodyImpact shortArm = ResolvePlanarBodyImpact(0, 15.0f, 0, -0.3f, 1.9f,
		mass, inertia, 0, -1.0f, 0.06f, 0.45f, 1.0f);
	float energyBefore = 0.5f * mass * (4.0f * 4.0f + 14.0f * 14.0f);
	float energyAfter = 0.5f * mass * (right.velocityX * right.velocityX
		+ right.velocityY * right.velocityY)
		+ 0.5f * inertia * right.yawRateDelta * right.yawRateDelta;
	bool boundsOk = shortArm.valid
		&& std::fabs(corner.yawRateDelta) > std::fabs(shortArm.yawRateDelta)
		&& energyAfter <= energyBefore;
	PlanarBodyImpact badNormal = ResolvePlanarBodyImpact(0, 15.0f, 0, 0, 1.9f,
		mass, inertia, 0, 0, 0.06f, 0.45f, 1.0f);
	PlanarBodyImpact badMass = ResolvePlanarBodyImpact(0, 15.0f, 0, 0, 1.9f,
		0.5f, inertia, 0, -1.0f, 0.06f, 0.45f, 1.0f);
	bool rejectOk = !badNormal.valid && !badMass.valid;
	bool pass = headOk && cornerOk && mirrorOk && frictionOk && boundsOk && rejectOk;
	std::printf("planar body    head %.2f/%.3f corner %+.2f mirror %+.2f/%+.2f "
		"friction %.2f/%.2f/%.2f energy %.0f/%.0f %s\n",
		head.velocityY, head.yawRateDelta, corner.yawRateDelta,
		left.yawRateDelta, right.yawRateDelta,
		slick.velocityX, mid.velocityX, grippy.velocityX,
		energyBefore, energyAfter, pass ? "PASS" : "FAIL");
	return pass;
}

static void SprungRig(Parameters& p, State& state, FrameInput& input, float rate)
{
	p.rideFrequencyHz = 1.5f;
	p.rideDampingRatio = 0.30f;
	Reset(state, p);
	state.sprungRestTime = 1.0f;
	input = FrameInput();
	input.dt = 1.0f / rate;
	input.sprungMeasured = true;
	SetSupport(input, true);
}

static bool SprungCalibrationGate()
{
	//biased authored rest: the self-measured reference absorbs it, the body sits level
	Parameters p;
	State state;
	FrameInput input;
	SprungRig(p, state, input, 75.0f);
	state.sprungRestTime = 0;
	for (int w = 0; w < kPatchCount; w++)
		input.springDeflection[w] = w < 2 ? 0.06f : -0.03f;
	bool earlyInvalid = true;
	for (int frame = 0; frame < 225; frame++) {
		if (!StepFrame(state, p, input)) return false;
		if (frame < 40 && state.sprungValid) earlyInvalid = false;
	}
	bool level = state.sprungValid && std::fabs(state.sprungPitch) < 0.01f
		&& std::fabs(state.sprungHeave) < 0.01f
		&& Near(state.sprungRest[0], 0.06f, 0.002f)
		&& Near(state.sprungRest[2], -0.03f, 0.002f);
	//two corners lost: the body holds instead of integrating to an escape
	float heldHeave = state.sprungHeave;
	input.supported[2] = input.supported[3] = false;
	input.support[2] = input.support[3] = 0;
	for (int frame = 0; frame < 75; frame++)
		if (!StepFrame(state, p, input)) return false;
	bool held = !state.sprungValid && state.sprungResets == 0
		&& Near(state.sprungHeave, heldHeave, 0.0001f);
	input.supported[2] = input.supported[3] = true;
	input.support[2] = input.support[3] = 1.0f;
	for (int frame = 0; frame < 75; frame++)
		if (!StepFrame(state, p, input)) return false;
	bool resumed = state.sprungValid && state.sprungResets == 0;
	bool pass = earlyInvalid && level && held && resumed;
	std::printf("sprung calib   early %u level %u rest %.3f/%.3f held %u resumed %u %s\n",
		earlyInvalid ? 1 : 0, level ? 1 : 0, state.sprungRest[0], state.sprungRest[2],
		held ? 1 : 0, resumed ? 1 : 0, pass ? "PASS" : "FAIL");
	return pass;
}

static void SprungScript(FrameInput& input, float t)
{
	for (int w = 0; w < kPatchCount; w++) {
		float phase = w * 1.7f;
		input.springDeflection[w] = 0.02f * std::sin(6.2832f * 1.1f * t + phase)
			+ 0.012f * std::sin(6.2832f * 3.7f * t + phase * 2.0f);
		input.springDeflectionRate[w] =
			0.02f * 6.2832f * 1.1f * std::cos(6.2832f * 1.1f * t + phase)
			+ 0.012f * 6.2832f * 3.7f * std::cos(6.2832f * 3.7f * t + phase * 2.0f);
	}
}

static bool SprungSettleGate()
{
	Parameters p;
	State state;
	FrameInput input;
	SprungRig(p, state, input, 75.0f);
	state.sprungValid = true;
	state.sprungHeave = 0.06f;
	int crossings = 0;
	float previous = state.sprungHeave, lastCross = -1.0f, period = 0;
	int periods = 0;
	float tail = 0;
	for (int frame = 0; frame < 750; frame++) {
		if (!StepFrame(state, p, input)) return false;
		float t = (frame + 1) / 75.0f;
		if (previous > 0 && state.sprungHeave <= 0) {
			if (lastCross > 0) { period += t - lastCross; periods++; }
			lastCross = t;
			crossings++;
		}
		previous = state.sprungHeave;
		if (t > 8.0f && std::fabs(state.sprungHeave) > tail)
			tail = std::fabs(state.sprungHeave);
	}
	float hz = periods > 0 ? 1.0f / (period / periods) : 0;
	bool pass = state.sprungValid && crossings >= 2
		&& Near(hz, 1.5f, 0.15f) && tail < 0.003f && state.sprungResets == 0;
	std::printf("sprung settle  hz %.2f tail %.4f resets %u %s\n",
		hz, tail, state.sprungResets, pass ? "PASS" : "FAIL");
	return pass;
}

static bool SprungConservationGate()
{
	Parameters p;
	State state;
	FrameInput input;
	SprungRig(p, state, input, 75.0f);
	float weight = p.mass * 9.81f;
	float sum = 0;
	int samples = 0;
	float bumpAvg = 0;
	for (int frame = 0; frame < 300; frame++) {
		float t = frame / 75.0f;
		SprungScript(input, t);
		if (!StepFrame(state, p, input)) return false;
		if (t >= 3.0f) {
			float total = 0;
			for (int w = 0; w < kPatchCount; w++) total += state.sprungLoadAvg[w];
			sum += total; samples++;
		}
	}
	float rough = samples ? sum / samples : 0;
	//single-wheel step bump, held: its corner takes more, the average total holds
	SprungRig(p, state, input, 75.0f);
	float staticFL = 0;
	sum = 0; samples = 0;
	for (int frame = 0; frame < 450; frame++) {
		float t = frame / 75.0f;
		if (t > 2.0f) input.springDeflection[0] = 0.05f;
		if (!StepFrame(state, p, input)) return false;
		if (t <= 2.0f) staticFL = state.sprungLoadAvg[0];
		if (t >= 5.0f) {
			float total = 0;
			for (int w = 0; w < kPatchCount; w++) total += state.sprungLoadAvg[w];
			sum += total; samples++;
			bumpAvg = state.sprungLoadAvg[0];
		}
	}
	float bumped = samples ? sum / samples : 0;
	bool pass = Near(rough / weight, 1.0f, 0.05f) && Near(bumped / weight, 1.0f, 0.05f)
		&& bumpAvg > staticFL * 1.08f;
	std::printf("sprung conserve rough %.3f bump %.3f corner %.0f/%.0f %s\n",
		rough / weight, bumped / weight, staticFL, bumpAvg, pass ? "PASS" : "FAIL");
	return pass;
}

static bool SprungStopAndParityGate()
{
	//repeated bump-stop strikes must not pump energy in
	Parameters p;
	State state;
	FrameInput input;
	SprungRig(p, state, input, 75.0f);
	float strikePeak[6] = {};
	for (int frame = 0; frame < 900; frame++) {
		float t = frame / 75.0f;
		int cycle = (int)(t / 2.0f);
		float local = t - cycle * 2.0f;
		float u = local < 0.25f ? 0.19f : 0;
		for (int w = 0; w < kPatchCount; w++) {
			input.springDeflection[w] = u;
			input.springDeflectionRate[w] = 0;
		}
		if (!StepFrame(state, p, input)) return false;
		if (cycle < 6 && std::fabs(state.sprungHeaveVel) > strikePeak[cycle])
			strikePeak[cycle] = std::fabs(state.sprungHeaveVel);
	}
	bool bounded = state.sprungResets == 0;
	for (int c = 3; c < 6 && bounded; c++)
		if (strikePeak[c] > strikePeak[2] * 1.10f) bounded = false;
	//rate parity: the same script lands the same state at 30/60/75/120 Hz
	float rates[4] = { 30.0f, 60.0f, 75.0f, 120.0f };
	float heave[4], pitch[4], roll[4];
	for (int r = 0; r < 4; r++) {
		Parameters pr;
		State sr;
		FrameInput ir;
		SprungRig(pr, sr, ir, rates[r]);
		int frames = (int)(2.0f * rates[r] + 0.5f);
		for (int frame = 0; frame < frames; frame++) {
			SprungScript(ir, frame / rates[r]);
			if (!StepFrame(sr, pr, ir)) return false;
		}
		heave[r] = sr.sprungHeave; pitch[r] = sr.sprungPitch; roll[r] = sr.sprungRoll;
	}
	bool parity = true;
	for (int r = 0; r < 4; r++)
		if (std::fabs(heave[r] - heave[3]) > 0.005f
			|| std::fabs(pitch[r] - pitch[3]) > 0.01f
			|| std::fabs(roll[r] - roll[3]) > 0.01f) parity = false;
	//a NaN sample falls back to the analytic model and recovers
	Parameters pf;
	State sf;
	FrameInput inf;
	SprungRig(pf, sf, inf, 75.0f);
	for (int frame = 0; frame < 30; frame++) StepFrame(sf, pf, inf);
	bool wasValid = sf.sprungValid;
	inf.springDeflection[1] = 0.0f / 0.0f;
	StepFrame(sf, pf, inf);
	bool dropped = !sf.sprungValid && sf.sprungResets >= 1 && sf.sumLoad > 1.0f;
	inf.springDeflection[1] = 0;
	for (int frame = 0; frame < 30; frame++) StepFrame(sf, pf, inf);
	bool recovered = sf.sprungValid;
	bool pass = bounded && parity && wasValid && dropped && recovered;
	std::printf("sprung stops   peak %.2f/%.2f parity %.4f/%.4f/%.4f fallback %u%u%u %s\n",
		strikePeak[2], strikePeak[5], heave[0] - heave[3], pitch[0] - pitch[3],
		roll[0] - roll[3], wasValid ? 1 : 0, dropped ? 1 : 0, recovered ? 1 : 0,
		pass ? "PASS" : "FAIL");
	return pass;
}

static float SlipPowerSum(float lateral, bool wheelspin)
{
	Parameters p;
	State state;
	Reset(state, p);
	state.forward = wheelspin ? 5.0f : 20.0f;
	state.left = lateral;
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	SetSupport(input, true);
	for (int w = 0; w < kPatchCount; w++) {
		float radius = w < 2 ? p.wheelRadiusF : p.wheelRadiusR;
		state.patch[w].wheelOmega = state.forward / radius;
		if (wheelspin) input.surfaceFriction[w] = 0.4f;
	}
	if (wheelspin) {
		input.drivetrain = true;
		input.engineOn = true;
		input.positivePowerAllowed = true;
		input.throttle = 1.0f;
		input.driveDirection = 1.0f;
		state.clutch = 1.0f;
		state.engineOmega = state.patch[2].wheelOmega * TransmissionRatio(state, p);
	}
	for (int frame = 0; frame < 30; frame++)
		if (!StepFrame(state, p, input)) return -1.0f;
	float sum = 0;
	for (int w = 0; w < kPatchCount; w++)
		sum += state.patch[w].slipPower;
	return sum;
}

static void CarTractionRun(bool tc, float grade, float friction, float torque,
	float* outSpeed, float* outSpin, float* outScaleMin, float aid = 0, float aidSlipQ = 3.0f)
{
	Parameters p;
	p.tractionControl = tc;
	p.mass = 6000.0f;
	p.engineTorque = torque;
	State state;
	Reset(state, p);
	state.forward = 3.0f;
	state.clutch = 1.0f;
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.drivetrain = true;
	input.engineOn = true;
	input.positivePowerAllowed = true;
	input.throttle = 1.0f;
	input.driveDirection = 1.0f;
	input.integrate = true;
	input.gradeAcceleration = grade;
	input.tractionAid = aid;
	input.tractionAidSlipQ = aidSlipQ;
	SetSupport(input, true);
	for (int w = 0; w < kPatchCount; w++) {
		float radius = w < 2 ? p.wheelRadiusF : p.wheelRadiusR;
		state.patch[w].wheelOmega = 3.0f / radius;
		input.surfaceFriction[w] = friction;
	}
	state.engineOmega = state.patch[2].wheelOmega * TransmissionRatio(state, p);
	*outSpin = 0; *outScaleMin = 1.0f;
	for (int frame = 0; frame < 300; frame++) {
		if (!StepFrame(state, p, input)) return;
		float sv = state.patch[2].wheelOmega * p.wheelRadiusR
			- state.patch[2].velocityLong;
		if (frame > 30 && sv > *outSpin) *outSpin = sv;
		if (state.carTractionScale < *outScaleMin) *outScaleMin = state.carTractionScale;
	}
	*outSpeed = state.forward;
}

static bool CarTractionGate()
{
	//no past-peak falloff in the tanh law, so the contract is: hold the marginal
	//grade at parity, and cut runaway spin on the loose flat without losing launch
	float gSpeed[2], gSpin[2], gScale[2];
	float fSpeed[2], fSpin[2], fScale[2];
	for (int run = 0; run < 2; run++) {
		CarTractionRun(run == 1, -2.5f, 0.35f, 500.0f,
			&gSpeed[run], &gSpin[run], &gScale[run]);
		CarTractionRun(run == 1, 0, 0.30f, 700.0f,
			&fSpeed[run], &fSpin[run], &fScale[run]);
	}
	bool gradeOk = gSpeed[1] >= gSpeed[0] - 0.25f && gScale[0] == 1.0f;
	bool flatOk = fSpin[1] < fSpin[0] * 0.80f && fSpeed[1] >= fSpeed[0] * 0.95f
		&& fScale[1] < 0.9f;
	//a governor lent in full to a profile without one is that profile's own, half of it sits between, none is none
	float lSpeed[3], lSpin[3], lScale[3];
	const float lent[3] = {1.0f, 0.5f, 0.0f};
	for (int run = 0; run < 3; run++)
		CarTractionRun(false, 0, 0.30f, 700.0f, &lSpeed[run], &lSpin[run], &lScale[run], lent[run]);
	bool lentOk = lSpin[0] == fSpin[1] && lSpeed[0] == fSpeed[1] && lSpin[2] == fSpin[0] && lSpeed[2] == fSpeed[0]
		&& lScale[2] == 1.0f && lSpin[1] < fSpin[0] && lSpin[1] > fSpin[1];
	//a gentler hold spins less than the profile governor's own, and a profile that has one comes down to it:
	//all the way when lent in full, part of the way at half, not at all when nothing is lent or the lent hold is the higher
	float hSpeed[5], hSpin[5], hScale[5];
	CarTractionRun(false, 0, 0.30f, 700.0f, &hSpeed[0], &hSpin[0], &hScale[0], 1.0f, 1.0f);
	CarTractionRun(true, 0, 0.30f, 700.0f, &hSpeed[1], &hSpin[1], &hScale[1], 1.0f, 1.0f);
	CarTractionRun(true, 0, 0.30f, 700.0f, &hSpeed[2], &hSpin[2], &hScale[2], 0.5f, 1.0f);
	CarTractionRun(true, 0, 0.30f, 700.0f, &hSpeed[3], &hSpin[3], &hScale[3], 0.0f, 1.0f);
	CarTractionRun(true, 0, 0.30f, 700.0f, &hSpeed[4], &hSpin[4], &hScale[4], 1.0f, 9.0f);
	lentOk = lentOk && hSpin[0] < fSpin[1] * 0.6f && hSpeed[0] > 3.0f && hSpin[1] == hSpin[0] && hSpeed[1] == hSpeed[0]
		&& hSpin[2] > hSpin[1] && hSpin[2] < fSpin[1] && hSpin[3] == fSpin[1] && hSpeed[3] == fSpeed[1]
		&& hSpin[4] == fSpin[1] && hSpeed[4] == fSpeed[1];
	bool pass = gradeOk && flatOk && lentOk;
	std::printf("car traction   grade %.2f->%.2f (spin %.1f->%.1f) flat %.2f->%.2f "
		"(spin %.1f->%.1f scale %.2f) %s\n",
		gSpeed[0], gSpeed[1], gSpin[0], gSpin[1], fSpeed[0], fSpeed[1],
		fSpin[0], fSpin[1], fScale[1], pass ? "PASS" : "FAIL");
	return pass;
}

static bool SlipPowerGate()
{
	float rolling = SlipPowerSum(0, false);
	float sliding = SlipPowerSum(4.0f, false);
	float spinning = SlipPowerSum(0, true);
	bool pass = rolling >= 0 && sliding > 1000.0f && spinning > 200.0f
		&& sliding > rolling * 10.0f && spinning > rolling * 10.0f;
	std::printf("slip power     roll %.0f slide %.0f spin %.0f %s\n",
		rolling, sliding, spinning, pass ? "PASS" : "FAIL");
	return pass;
}

static bool WallContactGate()
{
	float direction = ResolveWallProbeDirection(0, 0, 1.0f);
	direction = ResolveWallProbeDirection(-0.01f, 0, direction);
	bool heldForward = direction > 0;
	direction = ResolveWallProbeDirection(0, -1.0f, direction);
	bool requestedReverse = direction < 0;
	direction = ResolveWallProbeDirection(0.01f, 0, direction);
	bool heldReverse = direction < 0;
	direction = ResolveWallProbeDirection(0.3f, -1.0f, direction);
	bool travelWins = direction > 0;

	WallContactState state;
	WallContactDecision gentle = UpdateWallContact(state, true, 0.2f, 1.0f / 75.0f);
	WallContactDecision held = UpdateWallContact(state, true, 8.0f, 1.0f / 75.0f);
	WallContactDecision clear1 = UpdateWallContact(state, false, 0, 0.02f);
	WallContactDecision flicker = UpdateWallContact(state, true, 8.0f, 1.0f / 75.0f);
	UpdateWallContact(state, false, 0, 0.02f);
	WallContactDecision clear2 = UpdateWallContact(state, false, 0, 0.021f);
	WallContactDecision impact = UpdateWallContact(state, true, 8.0f, 1.0f / 75.0f);

	PlanarContact into = ConstrainPlanarContact(3.0f, 4.0f, 1.0f, 0);
	PlanarContact away = ConstrainPlanarContact(-3.0f, 4.0f, 1.0f, 0);
	PlanarContact invalid = ConstrainPlanarContact(3.0f, 4.0f, 0, 0);
	bool pass = heldForward && requestedReverse && heldReverse && travelWins
		&& gentle.entered && !gentle.impact && !held.entered && !held.impact
		&& !clear1.separated && !flicker.entered && !flicker.impact
		&& clear2.separated && impact.entered && impact.impact
		&& into.valid && Near(into.velocityX, 0, 0.001f)
		&& Near(into.velocityY, 4.0f, 0.001f)
		&& Near(into.removedNormal, 3.0f, 0.001f)
		&& away.valid && Near(away.velocityX, -3.0f, 0.001f)
		&& Near(away.velocityY, 4.0f, 0.001f) && away.removedNormal == 0
		&& !invalid.valid;
	std::printf("wall contact dir %u%u%u%u gate %u%u%u constraint %.1f/%.1f %s\n",
		heldForward ? 1 : 0, requestedReverse ? 1 : 0,
		heldReverse ? 1 : 0, travelWins ? 1 : 0,
		gentle.impact ? 1 : 0, held.impact ? 1 : 0,
		impact.impact ? 1 : 0, into.velocityX, into.velocityY,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool SuspensionLoadGate()
{
	Parameters p;
	p.suspensionLoadBlend = 0.25f;
	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.prescribedLongitudinal = true;
	SetSupport(input, true);
	for (int w = 0; w < kPatchCount; w++) input.suspensionLoad[w] = 1000.0f;
	if (!StepFrame(state, p, input)) return false;
	float baseline = state.patch[0].normalLoad;
	float baselineFront = state.patch[0].normalLoad + state.patch[1].normalLoad;
	float baselineRear = state.patch[2].normalLoad + state.patch[3].normalLoad;
	input.suspensionLoad[0] = 2000.0f;
	if (!StepFrame(state, p, input)) return false;
	float weight = p.mass * 9.81f;
	float front = state.patch[0].normalLoad + state.patch[1].normalLoad;
	float rear = state.patch[2].normalLoad + state.patch[3].normalLoad;
	bool pass = state.patch[0].normalLoad > baseline + 200.0f
		&& std::fabs(front - baselineFront) < 0.5f
		&& std::fabs(rear - baselineRear) < 0.5f
		&& std::fabs(state.sumLoad - weight) < 0.5f;
	std::printf("spring load    FL %.1f->%.1f axle %.1f/%.1f %.1f/%.1f sum %.2f/%.2f %s\n",
		baseline, state.patch[0].normalLoad, front, baselineFront,
		rear, baselineRear, state.sumLoad, weight,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool SuspensionAxleContractGate()
{
	Parameters p;
	p.suspensionLoadBlend = 0.20f;
	State state;
	Reset(state, p);
	state.loadAccelLong = 5.0f;
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.prescribedLongitudinal = true;
	input.loadTargetLong = 5.0f;
	input.normalAcceleration = 9.81f * std::cos(0.45f);
	SetSupport(input, true);
	input.suspensionLoad[0] = input.suspensionLoad[1] = 4000.0f;
	input.suspensionLoad[2] = 200.0f;
	input.suspensionLoad[3] = 600.0f;
	if (!StepFrame(state, p, input)) return false;
	float wheelbase = p.frontDistance + p.rearDistance;
	float weight = p.mass * input.normalAcceleration;
	float transfer = p.mass * state.loadAccelLong * p.cgHeight / wheelbase;
	float expectedFront = weight * p.rearDistance / wheelbase - transfer;
	float expectedRear = weight * p.frontDistance / wheelbase + transfer;
	float front = state.patch[0].normalLoad + state.patch[1].normalLoad;
	float rear = state.patch[2].normalLoad + state.patch[3].normalLoad;
	bool pass = std::fabs(front - expectedFront) < 0.5f
		&& std::fabs(rear - expectedRear) < 0.5f
		&& state.patch[3].normalLoad > state.patch[2].normalLoad
		&& std::fabs(state.sumLoad - weight) < 0.5f;
	std::printf("spring axle    front %.1f/%.1f rear %.1f/%.1f split %.1f/%.1f %s\n",
		front, expectedFront, rear, expectedRear,
		state.patch[2].normalLoad, state.patch[3].normalLoad,
		pass ? "PASS" : "FAIL");
	return pass;
}

static float SplitBrakeYaw(float leftMu, float rightMu)
{
	Parameters p;
	State state;
	Reset(state, p);
	state.forward = 20.0f;
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.prescribedLongitudinal = true;
	SetSupport(input, true);
	for (int w = 0; w < kPatchCount; w++) {
		input.longitudinalRequest[w] = -20000.0f;
		input.longitudinalEnabled[w] = true;
		input.surfaceFriction[w] = (w & 1) ? rightMu : leftMu;
	}
	for (int frame = 0; frame < 75; frame++)
		if (!StepFrame(state, p, input)) return 0;
	return state.yawMoment;
}

static bool SplitSurfaceGate()
{
	float highLeft = SplitBrakeYaw(1.05f, 0.55f);
	float highRight = SplitBrakeYaw(0.55f, 1.05f);
	bool pass = highLeft > 100.0f && highRight < -100.0f
		&& Near(highLeft, -highRight, 0.01f);
	std::printf("split surface  yaw %.1f/%.1f %s\n", highLeft, highRight,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool SurfaceHysteresisGate()
{
	SurfaceMemory memory;
	const float step = 1.0f / 75.0f;
	bool initial = AdvanceSurface(memory, 1, true, step, 0.12f)
		&& memory.stable == 1;
	bool noisy = !AdvanceSurface(memory, 0, true, step, 0.12f)
		&& memory.stable == 1;
	AdvanceSurface(memory, 1, true, step, 0.12f);
	bool early = true;
	for (int frame = 0; frame < 8; frame++) {
		AdvanceSurface(memory, 0, true, step, 0.12f);
		if (memory.stable != 1) early = false;
	}
	bool changed = AdvanceSurface(memory, 0, true, step, 0.12f)
		&& memory.stable == 0;
	bool miss = !AdvanceSurface(memory, 3, false, step, 0.12f)
		&& memory.stable == 0;
	bool pass = initial && noisy && early && changed && miss;
	std::printf("surface memory init %u noise %u hold %u change %u miss %u %s\n",
		initial ? 1 : 0, noisy ? 1 : 0, early ? 1 : 0,
		changed ? 1 : 0, miss ? 1 : 0, pass ? "PASS" : "FAIL");
	return pass;
}

struct ControlResult
{
	float forward = 0;
	float yaw = 0;
};

static ControlResult RunControls(float throttle, float brake, float handbrake,
	float steering, bool moving)
{
	Parameters p;
	State state;
	Reset(state, p);
	if (moving) SeedSpeed(state, p, 20.0f, 2);
	FrameInput input;
	input.drivetrain = true;
	input.integrate = true;
	input.engineOn = true;
	input.throttle = throttle;
	input.brake = brake;
	input.handbrake = handbrake;
	input.steering = steering;
	input.driveDirection = throttle > 0 ? 1.0f : 0;
	SetSupport(input, true);
	for (int frame = 0; frame < 150; frame++) {
		input.dt = 1.0f / 75.0f;
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) break;
	}
	ControlResult result;
	result.forward = state.forward;
	result.yaw = state.yawRate;
	return result;
}

static bool AnalogueControlGate()
{
	ControlResult halfThrottle = RunControls(0.5f, 0, 0, 0, false);
	ControlResult fullThrottle = RunControls(1.0f, 0, 0, 0, false);
	ControlResult halfBrake = RunControls(0, 0.5f, 0, 0, true);
	ControlResult fullBrake = RunControls(0, 1.0f, 0, 0, true);
	ControlResult halfHand = RunControls(0, 0, 0.25f, 0, true);
	ControlResult fullHand = RunControls(0, 0, 1.0f, 0, true);
	ControlResult halfSteer = RunControls(0, 0, 0, 0.08f, true);
	ControlResult fullSteer = RunControls(0, 0, 0, 0.16f, true);
	bool pass = halfThrottle.forward > 0
		&& fullThrottle.forward > halfThrottle.forward + 0.5f
		&& halfBrake.forward > fullBrake.forward + 0.25f
		&& halfHand.forward > fullHand.forward + 0.10f
		&& std::fabs(halfSteer.yaw) > 0.01f
		&& std::fabs(fullSteer.yaw) > std::fabs(halfSteer.yaw) + 0.01f;
	std::printf("analogue       gas %.2f/%.2f brake %.2f/%.2f hand %.2f/%.2f yaw %.3f/%.3f %s\n",
		halfThrottle.forward, fullThrottle.forward,
		halfBrake.forward, fullBrake.forward, halfHand.forward, fullHand.forward,
		halfSteer.yaw, fullSteer.yaw, pass ? "PASS" : "FAIL");
	return pass;
}

static bool ContactReturnGate()
{
	Parameters p;
	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.prescribedLongitudinal = true;
	SetSupport(input, false);
	if (!StepFrame(state, p, input)) return false;
	SetSupport(input, true);
	if (!StepFrame(state, p, input)) return false;
	float first = state.sumLoad;
	for (int frame = 0; frame < 60; frame++)
		if (!StepFrame(state, p, input)) return false;
	float settled = state.sumLoad;
	float weight = p.mass * 9.81f;
	bool pass = first > 0 && first < weight * 0.30f
		&& std::fabs(settled - weight) < 0.5f
		&& state.nanCount == 0 && state.capacityCount == 0;
	std::printf("contact return  load %.1f->%.1f/%.1f %s\n",
		first, settled, weight, pass ? "PASS" : "FAIL");
	return pass;
}

struct ParkResult
{
	float speed = 0;
	float load = 0;
	float rearLoad = 0;
	float force = 0;
	bool latched = false;
	std::uint32_t bad = 0;
};

static ParkResult RunPark(int hz)
{
	Parameters p;
	p.friction = 0.90f;
	State state;
	Reset(state, p);
	FrameInput input;
	input.drivetrain = true;
	input.integrate = true;
	input.parkHold = true;
	input.gradeAcceleration = RoadPitchGradeAcceleration(0.45f);
	input.normalAcceleration = 9.81f * std::cos(0.45f);
	SetSupport(input, true);
	for (int w = 0; w < kPatchCount; w++) input.surfaceFriction[w] = 0.90f;
	float frame = 1.0f / hz;
	for (float time = 0; time < 3.0f - 0.000001f; time += frame) {
		input.dt = 3.0f - time < frame ? 3.0f - time : frame;
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) break;
	}
	ParkResult result;
	result.speed = state.forward;
	result.load = state.sumLoad;
	result.rearLoad = state.patch[2].normalLoad + state.patch[3].normalLoad;
	result.force = state.contactAccelerationLong * p.mass;
	result.latched = state.parkingBrake;
	result.bad = state.nanCount + state.negativeLoadCount + state.capacityCount;
	return result;
}

static bool ParkingGate()
{
	const int rates[] = { 30, 60, 75, 120 };
	bool pass = true;
	for (int rate : rates) {
		ParkResult result = RunPark(rate);
		float normalWeight = 1500.0f * 9.81f * std::cos(0.45f);
		float staticRear = normalWeight * (120.0f / 210.0f);
		bool ok = std::fabs(result.speed) < 0.01f && result.latched
			&& result.force > 6300.0f && result.force < 6500.0f
			&& std::fabs(result.load - normalWeight) < 0.5f
			&& result.rearLoad > staticRear + 1000.0f && result.bad == 0;
		std::printf("park grade     %3dHz u %.4f force %.0f load %.1f rear %.1f %s\n",
			rate, result.speed, result.force, result.load, result.rearLoad,
			ok ? "PASS" : "FAIL");
		if (!ok) pass = false;
	}
	return pass;
}

static bool ParkingRequestGate()
{
	bool engineOff = ParkingHoldRequested(false, 1.0f, 0);
	bool noDrive = ParkingHoldRequested(true, 0, 0);
	bool drive = !ParkingHoldRequested(true, 1.0f, 0);
	bool hillStart = ParkingHoldRequested(true, 1.0f, 1.0f);
	bool pass = engineOff && noDrive && drive && hillStart;
	std::printf("park request    off/idle/drive/hill %d/%d/%d/%d %s\n",
		engineOff, noDrive, drive, hillStart, pass ? "PASS" : "FAIL");
	return pass;
}

static bool MassAuthorityGate()
{
	Parameters light;
	light.engineTorque = 213.0f;
	light.clutchCapacity = 351.0f;
	Parameters heavy = light;
	heavy.mass = 2000.0f;
	DriveResult lightRun = RunDrive(kDriveLaunch, 75, 0.68f, false, 3, &light);
	DriveResult heavyRun = RunDrive(kDriveLaunch, 75, 0.68f, false, 3, &heavy);
	bool pass = heavyRun.forward < lightRun.forward - 1.0f
		&& heavyRun.distance < lightRun.distance - 4.0f
		&& lightRun.bad == 0 && heavyRun.bad == 0;
	std::printf("mass authority light %.2f/%.1f heavy %.2f/%.1f %s\n",
		lightRun.forward, lightRun.distance, heavyRun.forward, heavyRun.distance,
		pass ? "PASS" : "FAIL");
	return pass;
}

struct HillLaunchResult
{
	float speed = 0;
	float rearLoad = 0;
	float maxSlip = 0;
	std::uint32_t bad = 0;
};

static HillLaunchResult RunHillLaunch(bool contactTransfer, int hz)
{
	Parameters p;
	p.wheelRadiusF = p.wheelRadiusR = 28.5f / 70.0f;
	p.gearCount = 3;
	p.gearRatio[0] = 8.53f;
	p.gearRatio[1] = 5.55f;
	p.gearRatio[2] = 2.84f;
	p.reverseRatio = 11.77f;
	p.engineTorque = 213.0f;
	p.engineInertia = 0.36f;
	p.clutchCapacity = 351.0f;
	p.brakeTorque = 5692.0f;
	p.aeroDrag = 2.16f;
	p.friction = 0.90f;
	State state;
	Reset(state, p);
	FrameInput input;
	input.drivetrain = true;
	input.integrate = true;
	input.engineOn = true;
	input.throttle = 1;
	input.driveDirection = 1;
	input.gradeAcceleration = RoadPitchGradeAcceleration(0.45f);
	input.normalAcceleration = 9.81f * std::cos(0.45f);
	SetSupport(input, true);
	float frame = 1.0f / hz;
	HillLaunchResult result;
	for (float time = 0; time < 10.0f - 0.000001f; time += frame) {
		input.dt = 10.0f - time < frame ? 10.0f - time : frame;
		input.loadTargetLong = contactTransfer
			? state.contactAccelerationLong : state.accelerationLong;
		input.loadTargetLat = contactTransfer
			? state.contactAccelerationLat : state.accelerationLat;
		if (!StepFrame(state, p, input)) break;
		float slip = std::fabs(state.patch[2].slipRatio);
		if (std::fabs(state.patch[3].slipRatio) > slip)
			slip = std::fabs(state.patch[3].slipRatio);
		if (slip > result.maxSlip) result.maxSlip = slip;
	}
	result.speed = state.forward;
	result.rearLoad = state.patch[2].normalLoad + state.patch[3].normalLoad;
	result.bad = state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.clutchChatterCount;
	return result;
}

static bool HillWeightGate()
{
	HillLaunchResult netAcceleration = RunHillLaunch(false, 75);
	HillLaunchResult physical = RunHillLaunch(true, 75);
	bool pass = physical.speed > netAcceleration.speed + 0.20f
		&& physical.rearLoad > netAcceleration.rearLoad + 500.0f
		&& physical.bad == 0 && netAcceleration.bad == 0;
	std::printf("hill weight    net %.2f/%.0f contact %.2f/%.0f slip %.2f %s\n",
		netAcceleration.speed, netAcceleration.rearLoad, physical.speed, physical.rearLoad,
		physical.maxSlip, pass ? "PASS" : "FAIL");
	return pass;
}

static bool BicycleModeGate()
{
	Parameters p;
	p.bicycle = true;
	p.mass = 30.0f;
	p.frontDistance = p.rearDistance = 43.029f / 70.0f;
	p.halfTrack = 0;
	p.wheelRadiusF = p.wheelRadiusR = 24.5f / 70.0f;
	p.gearCount = 3;
	p.gearRatio[0] = 1.65f / p.finalDrive;
	p.gearRatio[1] = 1.0725f / p.finalDrive;
	p.gearRatio[2] = 0.55f / p.finalDrive;
	p.engineIdleRPM = 0;
	p.engineMaxRPM = 120.0f;
	p.engineTorque = 45.0f;
	p.engineInertia = 0.15f;
	p.engineFriction = 0.30f;
	p.engineFrictionRPM = 0.10f;
	p.engineIdleTorque = 0;
	p.engineIdleGain = 0;
	p.clutchCapacity = p.engineTorque * 1.65f;
	p.wheelInertiaF = 0.20f;
	p.wheelInertiaR = 0.25f;
	p.wheelDamping = 0.02f;
	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.steering = 0.18f;
	input.drivetrain = true;
	input.integrate = true;
	input.engineOn = true;
	input.throttle = 1.0f;
	input.driveDirection = 1.0f;
	SetSupport(input, true);
	for (int frame = 0; frame < 225; frame++) {
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) return false;
	}
	float loadError = std::fabs(state.sumLoad - p.mass * 9.81f);
	bool inactive = state.patch[1].normalLoad == 0 && state.patch[3].normalLoad == 0
		&& state.patch[1].forceLong == 0 && state.patch[1].forceLat == 0
		&& state.patch[3].forceLong == 0 && state.patch[3].forceLat == 0
		&& state.patch[1].wheelOmega == 0 && state.patch[3].wheelOmega == 0;
	bool geometry = state.patch[0].y == 0 && state.patch[2].y == 0
		&& std::fabs(state.patch[0].steer - input.steering) < 0.0001f
		&& state.patch[1].steer == 0;
	bool drive = state.driveTorque[1] == 0 && state.driveTorque[3] == 0
		&& std::fabs(state.driveTorque[2]) > 0.01f && state.forward > 0.05f;
	State hill;
	Reset(hill, p);
	FrameInput hillInput;
	hillInput.dt = 1.0f / 75.0f;
	hillInput.drivetrain = true;
	hillInput.integrate = true;
	hillInput.engineOn = true;
	hillInput.throttle = 1.0f;
	hillInput.driveDirection = 1.0f;
	hillInput.gradeAcceleration = RoadPitchGradeAcceleration(0.023f);
	SetSupport(hillInput, true);
	bool hillValid = true;
	for (int frame = 0; frame < 450; frame++) {
		hillInput.loadTargetLong = hill.contactAccelerationLong;
		hillInput.loadTargetLat = hill.contactAccelerationLat;
		if (!StepFrame(hill, p, hillInput)) {
			hillValid = false;
			break;
		}
	}
	bool pass = inactive && geometry && drive && loadError < 0.1f
		&& hillValid && hill.forward > 0.75f
		&& state.nanCount == 0 && state.negativeLoadCount == 0;
	std::printf("bicycle mode   u %.2f hill %.2f load %.1f/%.1f/%.1f/%.1f drive %.2f/%.2f steer %.3f/%.3f %s\n",
		state.forward, hill.forward, state.patch[0].normalLoad, state.patch[1].normalLoad,
		state.patch[2].normalLoad, state.patch[3].normalLoad,
		state.driveTorque[2], state.driveTorque[3],
		state.patch[0].steer, state.patch[1].steer, pass ? "PASS" : "FAIL");
	return pass;
}

static bool MotorcycleModeGate()
{
	Parameters p;
	p.bicycle = true;
	p.motorcycle = true;
	p.mass = 300.0f;
	p.frontDistance = 71.0f / 70.0f;
	p.rearDistance = 50.0f / 70.0f;
	p.halfTrack = 0;
	p.cgHeight = 42.0f / 70.0f;
	p.inertiaScale = 1.2f;
	p.cornerStiffnessF = 12000.0f;
	p.cornerStiffnessR = 13000.0f;
	p.wheelRadiusF = p.wheelRadiusR = 23.5f / 70.0f;
	p.gearCount = 4;
	float topSpeed = 4081.0f / 70.0f;
	float topCombined = RPMToOmega(p.engineMaxRPM) * p.wheelRadiusR / topSpeed;
	const float gearScale[4] = { 3.2f, 2.1f, 1.45f, 1.0f };
	for (int gear = 0; gear < 4; gear++)
		p.gearRatio[gear] = topCombined * gearScale[gear] / p.finalDrive;
	p.reverseRatio = RPMToOmega(p.engineMaxRPM) * p.wheelRadiusR / 2.0f / p.finalDrive;
	p.engineTorque = 90.0f;
	p.engineInertia = 0.32f + p.engineTorque * 0.0002f;
	p.clutchCapacity = p.engineTorque * 1.65f;
	p.boostTorque = 2.0f;
	p.brakeTorque = 1000.0f;
	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.steering = 0;
	input.drivetrain = true;
	input.integrate = true;
	input.engineOn = true;
	input.throttle = 1.0f;
	input.driveDirection = 1.0f;
	SetSupport(input, true);
	for (int frame = 0; frame < 750; frame++) {
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) return false;
	}
	float launchSpeed = state.forward;
	State boostState;
	Reset(boostState, p);
	FrameInput boostInput = input;
	boostInput.boost = true;
	for (int frame = 0; frame < 750; frame++) {
		boostInput.loadTargetLong = boostState.contactAccelerationLong;
		boostInput.loadTargetLat = boostState.contactAccelerationLat;
		if (!StepFrame(boostState, p, boostInput)) return false;
	}
	State hillState;
	Reset(hillState, p);
	FrameInput hillInput = input;
	hillInput.gradeAcceleration = RoadPitchGradeAcceleration(0.30f);
	hillInput.normalAcceleration = 9.81f * std::cos(0.30f);
	for (int frame = 0; frame < 750; frame++) {
		hillInput.loadTargetLong = hillState.contactAccelerationLong;
		hillInput.loadTargetLat = hillState.contactAccelerationLat;
		if (!StepFrame(hillState, p, hillInput)) return false;
	}
	input.throttle = 0;
	input.brake = 1.0f;
	input.driveDirection = 0;
	for (int frame = 0; frame < 300; frame++) {
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) return false;
	}
	bool inactive = state.patch[1].normalLoad == 0 && state.patch[3].normalLoad == 0
		&& state.patch[1].forceLong == 0 && state.patch[3].forceLong == 0
		&& state.patch[1].wheelOmega == 0 && state.patch[3].wheelOmega == 0;
	float engineRPM = OmegaToRPM(state.engineOmega);
	bool motor = launchSpeed > 12.0f && engineRPM > 0;
	bool calibration = std::fabs(960.0f / 4800.0f - p.mass / 1500.0f) < 0.0001f
		&& std::fabs(1040.0f / 5200.0f - p.mass / 1500.0f) < 0.0001f
		&& std::fabs(84.0f / 420.0f - p.mass / 1500.0f) < 0.0001f
		&& std::fabs(68.0f / 340.0f - p.mass / 1500.0f) < 0.0001f
		&& std::fabs(p.cornerStiffnessF / 60000.0f - p.mass / 1500.0f) < 0.0001f
		&& std::fabs(p.cornerStiffnessR / 65000.0f - p.mass / 1500.0f) < 0.0001f;
	bool pass = inactive && motor && calibration && boostState.forward > launchSpeed + 2.0f
		&& hillState.forward > 3.0f && std::fabs(state.forward) < 0.10f
		&& std::fabs(state.sumLoad - p.mass * 9.81f) < 0.5f
		&& state.nanCount == 0
		&& state.negativeLoadCount == 0 && state.capacityCount == 0
		&& boostState.nanCount == 0 && boostState.negativeLoadCount == 0
		&& hillState.nanCount == 0 && hillState.negativeLoadCount == 0;
	std::printf("motorcycle mode launch %.2f boost %.2f hill %.2f stop %.3f rpm %.0f g%u load %.0f/%.0f scale %u %s\n",
		launchSpeed, boostState.forward, hillState.forward, state.forward, engineRPM, state.gear,
		state.patch[0].normalLoad, state.patch[2].normalLoad,
		calibration ? 1 : 0, pass ? "PASS" : "FAIL");
	return pass;
}

struct BicycleBalanceResult
{
	float peakYaw = 0;
	float peakLean = 0;
	float turnYaw = 0;
	float turnLean = 0;
	float finalYaw = 0;
	float finalLean = 0;
	std::uint32_t bad = 0;
};

static BicycleBalanceResult RunBicycleBalance(int hz, float command)
{
	Parameters p;
	p.bicycle = true;
	p.balanceSteering = true;
	p.mass = 30.0f;
	p.frontDistance = p.rearDistance = 43.029f / 70.0f;
	p.cgHeight = 32.0f / 70.0f;
	p.inertiaScale = 1.2f;
	p.cornerStiffnessF = 6000.0f;
	p.cornerStiffnessR = 6500.0f;
	p.wheelRadiusF = p.wheelRadiusR = 24.5f / 70.0f;
	State state;
	Reset(state, p);
	state.forward = 8.0f;
	FrameInput input;
	input.integrate = true;
	input.motorcycleLateralG = 0.45f;
	input.motorcycleHandlingPreset = kHandlingBalanced;
	SetSupport(input, true);
	MotorcycleControlPreset preset = ResolveMotorcycleControlPreset(kHandlingBalanced);
	BicycleBalanceResult result;
	float frameStep = 1.0f / hz;
	for (float time = 0; time < 5.0f - 0.000001f; time += input.dt) {
		input.dt = 5.0f - time < frameStep ? 5.0f - time : frameStep;
		float rider = time >= 0.40f && time < 1.40f ? command : 0;
		input.steering = MotorcycleLowSpeedSteering(rider, preset);
		input.motorcycleRiderCommand = ShapeMotorcycleRiderIntent(rider, preset);
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		result.peakYaw = std::fmax(result.peakYaw, std::fabs(state.yawRate));
		result.peakLean = std::fmax(result.peakLean, std::fabs(state.leanAngle));
		if (time >= 1.20f && result.turnYaw == 0) {
			result.turnYaw = state.yawRate;
			result.turnLean = state.leanAngle;
		}
	}
	result.finalYaw = state.yawRate;
	result.finalLean = state.leanAngle;
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.powerCount + state.lateralSignCount;
	return result;
}

static bool BicycleBalanceSteeringGate()
{
	BicycleBalanceResult base = RunBicycleBalance(75, 1.0f);
	BicycleBalanceResult mirror = RunBicycleBalance(75, -1.0f);
	bool rates = true;
	const int testRates[] = { 30, 60, 75, 120 };
	for (int hz : testRates) {
		BicycleBalanceResult result = RunBicycleBalance(hz, 1.0f);
		rates = rates && result.bad == 0
			&& Near(result.turnYaw, base.turnYaw, 0.04f)
			&& Near(result.turnLean, base.turnLean, 0.025f)
			&& Near(result.finalYaw, base.finalYaw, 0.02f);
	}
	bool directional = base.turnYaw > 0.15f && base.turnLean < -0.10f
		&& mirror.turnYaw < -0.15f && mirror.turnLean > 0.10f
		&& Near(base.turnYaw, -mirror.turnYaw, 0.01f)
		&& Near(base.turnLean, -mirror.turnLean, 0.01f);
	bool bounded = base.peakYaw < 1.0f && mirror.peakYaw < 1.0f
		&& base.peakLean < 0.55f && mirror.peakLean < 0.55f;
	bool settled = std::fabs(base.finalYaw) < 0.02f
		&& std::fabs(base.finalLean) < 0.02f
		&& std::fabs(mirror.finalYaw) < 0.02f
		&& std::fabs(mirror.finalLean) < 0.02f;
	bool pass = directional && bounded && settled && rates
		&& base.bad == 0 && mirror.bad == 0;
	std::printf("bicycle balance yaw %.3f peak %.3f lean %.3f peak %.3f mirror %.3f/%.3f settle %.4f/%.4f rates %u %s\n",
		base.turnYaw, base.peakYaw, base.turnLean, base.peakLean,
		mirror.turnYaw, mirror.turnLean, base.finalYaw, base.finalLean,
		rates ? 1 : 0, pass ? "PASS" : "FAIL");
	return pass;
}

static bool SingleTrackLeanGate()
{
	float left = SingleTrackLeanTarget(8.0f, 0.02f, 1.1f, 0.48f);
	float right = SingleTrackLeanTarget(8.0f, -0.02f, 1.1f, 0.48f);
	float reverse = SingleTrackLeanTarget(-8.0f, 0.02f, 1.1f, 0.48f);
	float capped = SingleTrackLeanTarget(30.0f, 0.50f, 1.1f, 0.48f);
	bool direction = left > 0 && right < 0 && reverse < 0
		&& Near(left, -right, 0.0001f) && Near(left, -reverse, 0.0001f);
	bool bounds = capped == 0.48f
		&& SingleTrackLeanTarget(NAN, 0.02f, 1.1f, 0.48f) == 0
		&& SingleTrackLeanTarget(8.0f, 0.02f, 0, 0.48f) == 0;
	Parameters p;
	p.bicycle = true;
	p.mass = 25.0f;
	p.frontDistance = p.rearDistance = 36.0f / 70.0f;
	p.inertiaScale = 1.15f;
	p.cornerStiffnessF = 5000.0f;
	p.cornerStiffnessR = 5500.0f;
	State state;
	Reset(state, p);
	state.forward = 7.0f;
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.integrate = true;
	input.steering = -0.20f;
	SetSupport(input, true);
	for (int frame = 0; frame < 75; frame++) {
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		StepFrame(state, p, input);
	}
	float presented = SingleTrackLeanTarget(state.forward, 0.20f,
		p.frontDistance + p.rearDistance, 0.48f);
	bool physical = state.yawRate < -0.10f && state.contactAccelerationLat < 0
		&& presented > 0;
	bool pass = direction && bounds && physical;
	std::printf("singletrack lean rack %.3f/%+.3f reverse %.3f cap %.3f yaw %.3f ay %.3f visual %.3f %s\n",
		left, right, reverse, capped, state.yawRate,
		state.contactAccelerationLat, presented, pass ? "PASS" : "FAIL");
	return pass;
}

struct MotorcycleRollResult
{
	float firstSteer = 0;
	float turnLean = 0;
	float turnYaw = 0;
	float peakLeft = 0;
	float finalLean = 0;
	float finalYaw = 0;
	float finalLeft = 0;
	std::uint32_t bad = 0;
};

static Parameters MotorcyclePhysicsParameters(float mass)
{
	Parameters p;
	p.bicycle = true;
	p.motorcycle = true;
	p.mass = mass;
	p.frontDistance = 71.0f / 70.0f;
	p.rearDistance = 50.0f / 70.0f;
	p.cgHeight = 42.0f / 70.0f;
	p.inertiaScale = 2.0f;
	p.cornerStiffnessF = 12000.0f * mass / 300.0f;
	p.cornerStiffnessR = 17000.0f * mass / 300.0f;
	p.wheelRadiusF = p.wheelRadiusR = 23.5f / 70.0f;
	return p;
}

static MotorcycleRollResult RunMotorcycleRoll(int hz, float mass,
	bool initialSlide = false, float riderCommand = 1.0f)
{
	Parameters p = MotorcyclePhysicsParameters(mass);
	State state;
	Reset(state, p);
	state.forward = initialSlide ? 8.0f : 16.0f;
	state.left = initialSlide ? 12.0f : 0;
	state.yawRate = initialSlide ? 1.0f : 0;
	state.leanAngle = initialSlide ? 0.25f : 0;
	FrameInput input;
	input.integrate = true;
	input.motorcycleLateralG = 0.5175f;
	input.motorcycleHandlingPreset = kHandlingBalanced;
	SetSupport(input, true);
	MotorcycleControlPreset preset = ResolveMotorcycleControlPreset(kHandlingBalanced);
	float frameStep = 1.0f / hz;
	float duration = initialSlide ? 6.0f : 5.0f;
	MotorcycleRollResult result;
	for (float time = 0; time < duration - 0.000001f; time += input.dt) {
		input.dt = duration - time < frameStep ? duration - time : frameStep;
		float rider = !initialSlide && time >= 0.40f && time < 1.80f
			? riderCommand : 0;
		input.steering = MotorcycleLowSpeedSteering(rider, preset);
		input.motorcycleRiderCommand = ShapeMotorcycleRiderIntent(rider, preset);
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		if (!initialSlide && time >= 0.40f && result.firstSteer == 0)
			result.firstSteer = state.patch[0].steer;
		if (!initialSlide && time >= 1.55f && result.turnLean == 0) {
			result.turnLean = state.leanAngle;
			result.turnYaw = state.yawRate;
		}
		if (std::fabs(state.left) > result.peakLeft)
			result.peakLeft = std::fabs(state.left);
	}
	result.finalLean = state.leanAngle;
	result.finalYaw = state.yawRate;
	result.finalLeft = state.left;
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.powerCount + state.lateralSignCount;
	return result;
}

static bool MotorcyclePhysicsGate()
{
	MotorcycleRollResult base = RunMotorcycleRoll(75, 300.0f);
	MotorcycleRollResult mirror = RunMotorcycleRoll(75, 300.0f, false, -1.0f);
	MotorcycleRollResult heavy = RunMotorcycleRoll(75, 600.0f);
	MotorcycleRollResult slide = RunMotorcycleRoll(75, 300.0f, true);
	MotorcycleRollResult small = RunMotorcycleRoll(75, 300.0f, false, 0.35f);
	MotorcycleRollResult large = RunMotorcycleRoll(75, 300.0f, false, 0.70f);
	bool rates = true;
	const int testRates[] = { 30, 60, 75, 120 };
	for (int hz : testRates) {
		MotorcycleRollResult result = RunMotorcycleRoll(hz, 300.0f);
		rates = rates && result.bad == 0
			&& Near(result.turnLean, base.turnLean, 0.025f)
			&& Near(result.turnYaw, base.turnYaw, 0.05f)
			&& Near(result.finalYaw, base.finalYaw, 0.02f);
	}
	float rackSpeed = SteeringReferenceSpeed(8.0f, 12.0f);
	Parameters tcParameters = MotorcyclePhysicsParameters(300.0f);
	State tcState;
	Reset(tcState, tcParameters);
	tcState.forward = 16.0f;
	tcState.engineOmega = RPMToOmega(5000.0f);
	tcState.patch[2].supported = true;
	tcState.patch[2].capacity = 1800.0f;
	tcState.patch[2].mu = 1.0f;
	tcState.patch[2].forceLat = 700.0f;
	FrameInput tcInput;
	tcInput.throttle = 1.0f;
	tcInput.normalAcceleration = 9.81f;
	float simThrottle = MotorcycleThrottleScale(tcState, tcParameters, tcInput);
	tcInput.motorcycleTractionControl = 1.0f;
	float balancedThrottle = MotorcycleThrottleScale(tcState, tcParameters, tcInput);
	tcState.leanAngle = 0.42f;
	tcState.patch[2].forceLat = 0;
	float recoveryThrottle = MotorcycleThrottleScale(tcState, tcParameters, tcInput);
	tcState.forward = 0;
	tcState.patch[2].forceLat = 700.0f;
	float crawlThrottle = MotorcycleThrottleScale(tcState, tcParameters, tcInput);
	tcState.forward = 2.8f;
	float transitionThrottle = MotorcycleThrottleScale(tcState, tcParameters, tcInput);
	bool causalTurn = base.firstSteer > 0 && base.turnLean < -0.15f
		&& base.turnYaw > 0.10f && mirror.firstSteer < 0
		&& mirror.turnLean > 0.15f && mirror.turnYaw < -0.10f
		&& Near(mirror.turnLean, -base.turnLean, 0.01f)
		&& Near(mirror.turnYaw, -base.turnYaw, 0.01f);
	bool settled = std::fabs(base.finalLean) < 0.01f
		&& std::fabs(base.finalYaw) < 0.01f && std::fabs(base.finalLeft) < 0.02f;
	bool massContract = Near(heavy.turnLean, base.turnLean, 0.01f)
		&& Near(heavy.turnYaw, base.turnYaw, 0.03f)
		&& Near(heavy.peakLeft, base.peakLeft, 0.03f);
	bool recovery = std::fabs(slide.finalLeft) < 1.0f
		&& std::fabs(slide.finalYaw) < 0.25f;
	bool rack = Near(rackSpeed, 14.4222f, 0.001f) && rackSpeed > 8.0f;
	bool tractionControl = simThrottle == 1.0f && balancedThrottle < 0.80f
		&& balancedThrottle > 0.10f && recoveryThrottle == 1.0f
		&& crawlThrottle == 1.0f
		&& transitionThrottle > 0.60f && transitionThrottle > balancedThrottle;
	float smallLean = std::fabs(small.turnLean);
	float largeLean = std::fabs(large.turnLean);
	bool proportional = small.turnLean < -0.03f && large.turnLean < small.turnLean
		&& largeLean > smallLean * 1.30f
		&& largeLean < smallLean * 2.70f
		&& largeLean < 0.30f;
	bool pass = causalTurn && settled && massContract && recovery && rack && rates
		&& tractionControl && proportional
		&& base.bad == 0 && mirror.bad == 0 && heavy.bad == 0 && slide.bad == 0;
	std::printf("motorcycle causal steer %.3f lean/yaw %.3f/%.3f mirror %.3f/%.3f settle %.4f/%.4f mass %.3f/%.3f slide %.2f/%.2f rack %.2f tc %.2f/%.2f/%.2f/%.2f/%.2f proportional %.3f/%.3f rates %u %s\n",
		base.firstSteer, base.turnLean, base.turnYaw, mirror.turnLean, mirror.turnYaw,
		base.finalLean, base.finalYaw,
		heavy.turnLean, heavy.turnYaw, slide.finalLeft, slide.finalYaw,
		rackSpeed, simThrottle, balancedThrottle, recoveryThrottle, crawlThrottle,
		transitionThrottle,
		small.turnLean, large.turnLean,
		rates ? 1 : 0, pass ? "PASS" : "FAIL");
	return pass;
}

static bool MotorcycleContactControlGate()
{
	Parameters p = MotorcyclePhysicsParameters(300.0f);
	State state;
	Reset(state, p);
	state.forward = 12.0f;
	MotorcycleControlPreset preset = ResolveMotorcycleControlPreset(kHandlingBalanced);
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.integrate = true;
	input.steering = MotorcycleLowSpeedSteering(1.0f, preset);
	input.motorcycleRiderCommand = ShapeMotorcycleRiderIntent(1.0f, preset);
	input.motorcycleLateralG = 0.5175f;
	input.motorcycleHandlingPreset = kHandlingBalanced;
	SetSupport(input, false);
	bool valid = StepFrame(state, p, input);
	float airSteer = state.patch[0].steer;
	float airForce = state.sumLeft;
	SetSupport(input, true);
	input.loadTargetLong = state.contactAccelerationLong;
	input.loadTargetLat = state.contactAccelerationLat;
	valid = StepFrame(state, p, input) && valid;
	float contactSteer = state.patch[0].steer;
	float contactForce = state.sumLeft;
	bool pass = valid && airSteer > 0 && contactSteer > airSteer
		&& contactSteer < p.motorcycleSteerLimit
		&& airForce == 0 && contactForce > 0
		&& state.motorcycleRiderCommand == 1.0f
		&& state.motorcycleTargetYaw > 0
		&& state.motorcycleYawError > 0
		&& state.motorcycleSteerFeedForward > 0
		&& state.motorcycleSteerYawFeedback > 0
		&& std::fabs(state.motorcycleSteerSideslipFeedback) < 0.001f;
	std::printf("motorcycle contact steer air/contact %.3f/%.3f force %.1f/%.1f command %.1f target/error %.3f/%.3f ff/yaw/beta %.3f/%.3f/%.3f %s\n",
		airSteer, contactSteer, airForce, contactForce,
		state.motorcycleRiderCommand, state.motorcycleTargetYaw,
		state.motorcycleYawError, state.motorcycleSteerFeedForward,
		state.motorcycleSteerYawFeedback,
		state.motorcycleSteerSideslipFeedback, pass ? "PASS" : "FAIL");
	return pass;
}

struct MotorcycleReversalResult
{
	float peakLean = 0;
	float peakLeanRate = 0;
	float peakYaw = 0;
	float peakLeft = 0;
	float finalYaw = 0;
	float finalLeft = 0;
	float oppositeYawTime = 0;
	float firstOppositeSteer = 0;
	float oppositeForceTime = 0;
	std::uint32_t bad = 0;
};

static MotorcycleReversalResult RunMotorcycleReversal()
{
	Parameters p = MotorcyclePhysicsParameters(300.0f);
	State state;
	Reset(state, p);
	state.forward = 12.0f;
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.integrate = true;
	SetSupport(input, true);
	MotorcycleControlPreset preset = ResolveMotorcycleControlPreset(kHandlingBalanced);
	input.motorcycleLateralG = 0.5175f;
	input.motorcycleHandlingPreset = kHandlingBalanced;
	MotorcycleReversalResult result;
	for (int frame = 0; frame < 300; frame++) {
		float rider = frame >= 15 && frame < 90 ? 1.0f
			: (frame >= 90 && frame < 195 ? -1.0f : 0);
		input.steering = MotorcycleLowSpeedSteering(rider, preset);
		input.motorcycleRiderCommand = ShapeMotorcycleRiderIntent(rider, preset);
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		if (frame >= 90) {
			if (frame == 90) result.firstOppositeSteer = state.patch[0].steer;
			result.peakLean = std::fmax(result.peakLean, std::fabs(state.leanAngle));
			result.peakLeanRate = std::fmax(result.peakLeanRate, std::fabs(state.leanRate));
			result.peakYaw = std::fmax(result.peakYaw, std::fabs(state.yawRate));
			result.peakLeft = std::fmax(result.peakLeft, std::fabs(state.left));
			if (result.oppositeForceTime == 0 && state.accelerationLat < -0.20f)
				result.oppositeForceTime = (frame - 90) * input.dt;
			if (result.oppositeYawTime == 0 && state.yawRate < -0.10f)
				result.oppositeYawTime = (frame - 90) * input.dt;
		}
	}
	result.finalYaw = std::fabs(state.yawRate);
	result.finalLeft = std::fabs(state.left);
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount;
	return result;
}

static bool MotorcycleReversalGate()
{
	MotorcycleReversalResult result = RunMotorcycleReversal();
	bool pass = result.bad == 0 && result.firstOppositeSteer < 0
		&& result.oppositeForceTime > 0 && result.oppositeForceTime < 0.35f
		&& result.oppositeYawTime > 0 && result.oppositeYawTime < 1.5f
		&& result.finalYaw < 0.02f && result.finalLeft < 0.02f;
	std::printf("motorcycle reverse steer %.3f force/yaw %.2f/%.2fs peak lean/rate/yaw/left %.3f/%.3f/%.3f/%.3f final %.3f/%.3f %s\n",
		result.firstOppositeSteer, result.oppositeForceTime, result.oppositeYawTime,
		result.peakLean, result.peakLeanRate, result.peakYaw, result.peakLeft,
		result.finalYaw, result.finalLeft, pass ? "PASS" : "FAIL");
	return pass;
}

struct MotorcycleLandingControlResult
{
	float firstContactSteer = 0;
	float peakLeft = 0;
	float peakYaw = 0;
	float peakCorrection = 0;
	float finalLeft = 0;
	float finalYaw = 0;
	bool counterSteered = false;
	std::uint32_t bad = 0;
};

static MotorcycleLandingControlResult RunMotorcycleLandingControl(int hz)
{
	Parameters p = MotorcyclePhysicsParameters(300.0f);
	State state;
	Reset(state, p);
	state.forward = 23.0f;
	state.left = -0.9f;
	state.yawRate = -0.20f;
	FrameInput input;
	input.integrate = true;
	input.motorcycleLateralG = 0.5175f;
	input.motorcycleHandlingPreset = kHandlingBalanced;
	MotorcycleControlPreset preset = ResolveMotorcycleControlPreset(kHandlingBalanced);
	float frameStep = 1.0f / hz;
	MotorcycleLandingControlResult result;
	for (float time = 0; time < 3.0f - 0.000001f;) {
		input.dt = 3.0f - time < frameStep ? 3.0f - time : frameStep;
		bool supported = time >= 0.40f;
		SetSupport(input, supported);
		float rider = time < 1.0f ? -1.0f : 0;
		input.steering = MotorcycleLowSpeedSteering(rider, preset);
		input.motorcycleRiderCommand = ShapeMotorcycleRiderIntent(rider, preset);
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		if (supported && result.firstContactSteer == 0)
			result.firstContactSteer = state.motorcycleSteerOutput;
		result.peakLeft = std::fmax(result.peakLeft, std::fabs(state.left));
		result.peakYaw = std::fmax(result.peakYaw, std::fabs(state.yawRate));
		result.peakCorrection = std::fmax(result.peakCorrection,
			std::fabs(state.motorcycleSteerCorrection));
		if ((rider != 0 && state.motorcycleSteerOutput * rider < 0)
			|| (rider == 0 && std::fabs(state.motorcycleSteerOutput) > 0.005f))
			result.counterSteered = true;
		time += input.dt;
	}
	result.finalLeft = std::fabs(state.left);
	result.finalYaw = std::fabs(state.yawRate);
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount;
	return result;
}

static bool MotorcycleLandingControlGate()
{
	MotorcycleLandingControlResult base = RunMotorcycleLandingControl(75);
	bool rates = true;
	const int testRates[] = { 30, 60, 75, 120 };
	for (int hz : testRates) {
		MotorcycleLandingControlResult result = RunMotorcycleLandingControl(hz);
		rates = rates && result.bad == 0
			&& Near(result.peakLeft, base.peakLeft, 0.20f)
			&& Near(result.peakYaw, base.peakYaw, 0.08f)
			&& Near(result.finalLeft, base.finalLeft, 0.02f)
			&& Near(result.finalYaw, base.finalYaw, 0.02f);
	}
	bool pass = base.bad == 0 && base.firstContactSteer < 0
		&& base.peakLeft < 5.0f && base.peakYaw < 1.0f
		&& base.peakCorrection > 0.02f && base.peakCorrection <= 0.1001f
		&& base.counterSteered && base.finalLeft < 0.05f
		&& base.finalYaw < 0.02f && rates;
	std::printf("motorcycle landing steer %.3f peak left/yaw %.2f/%.2f correction %.3f counter %u final %.3f/%.3f rates %u %s\n",
		base.firstContactSteer, base.peakLeft, base.peakYaw,
		base.peakCorrection, base.counterSteered ? 1 : 0,
		base.finalLeft, base.finalYaw, rates ? 1 : 0,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool MotorcycleIntentGate()
{
	MotorcycleControlPreset arcade = ResolveMotorcycleControlPreset(kHandlingArcade);
	MotorcycleControlPreset balanced = ResolveMotorcycleControlPreset(kHandlingBalanced);
	MotorcycleControlPreset sim = ResolveMotorcycleControlPreset(kHandlingSim);
	float arcadeHalf = ShapeMotorcycleRiderIntent(0.50f, arcade);
	float balancedHalf = ShapeMotorcycleRiderIntent(0.50f, balanced);
	float simHalf = ShapeMotorcycleRiderIntent(0.50f, sim);
	Parameters transitionParameters = MotorcyclePhysicsParameters(300.0f);
	State transitionState;
	Reset(transitionState, transitionParameters);
	float transitionControl = ShapeMotorcycleRiderIntent(0.50f, balanced);
	float transitionCommand = MotorcycleLowSpeedSteering(0.50f, balanced);
	float previousSteer = MotorcycleRiderControl(transitionState, transitionParameters,
		transitionCommand, transitionControl, 0.5175f, true, balanced).steering;
	float transitionDelta = 0;
	for (float speed = 1.55f; speed <= 5.50f; speed += 0.05f) {
		transitionState.forward = speed;
		float nextSteer = MotorcycleRiderControl(transitionState, transitionParameters,
			transitionCommand, transitionControl, 0.5175f, true, balanced).steering;
		float delta = std::fabs(nextSteer - previousSteer);
		if (delta > transitionDelta) transitionDelta = delta;
		previousSteer = nextSteer;
	}
	transitionState.forward = 12.0f;
	float directLeft = MotorcycleRiderControl(transitionState, transitionParameters,
		MotorcycleLowSpeedSteering(1.0f, balanced), 1.0f, 0.5175f,
		true, balanced).steering;
	float directRight = MotorcycleRiderControl(transitionState, transitionParameters,
		MotorcycleLowSpeedSteering(-1.0f, balanced), -1.0f, 0.5175f,
		true, balanced).steering;
	State trackingState;
	Reset(trackingState, transitionParameters);
	trackingState.forward = 12.0f;
	MotorcycleRiderOutput tracking = MotorcycleRiderControl(trackingState,
		transitionParameters, MotorcycleLowSpeedSteering(1.0f, balanced),
		1.0f, 0.5175f, true, balanced);
	trackingState.yawRate = tracking.targetYaw;
	MotorcycleRiderOutput yawSettled = MotorcycleRiderControl(trackingState,
		transitionParameters, MotorcycleLowSpeedSteering(1.0f, balanced),
		1.0f, 0.5175f, true, balanced);
	trackingState.yawRate = 0;
	trackingState.left = 6.0f;
	MotorcycleRiderOutput recovery = MotorcycleRiderControl(trackingState,
		transitionParameters, 0, 0, 0.5175f, true, balanced);
	trackingState.left = -6.0f;
	MotorcycleRiderOutput recoveryMirror = MotorcycleRiderControl(trackingState,
		transitionParameters, 0, 0, 0.5175f, true, balanced);
	MotorcycleRiderOutput unsupported = MotorcycleRiderControl(trackingState,
		transitionParameters, 0, 0, 0.5175f, false, balanced);
	bool endpoints = ShapeMotorcycleRiderIntent(1.0f, balanced) == 1.0f
		&& ShapeMotorcycleRiderIntent(-1.0f, balanced) == -1.0f
		&& directLeft > 0 && Near(directRight, -directLeft, 0.0001f);
	bool modes = balancedHalf < arcadeHalf && arcadeHalf < simHalf
		&& balanced.lowSpeedSteerDegrees < arcade.lowSpeedSteerDegrees
		&& arcade.lowSpeedSteerDegrees < sim.lowSpeedSteerDegrees;
	bool transition = transitionDelta < 0.012f;
	bool riderLoop = tracking.targetYaw > 0 && tracking.feedForward > 0
		&& tracking.yawFeedback > 0 && tracking.sideslipFeedback == 0
		&& tracking.steering > tracking.feedForward
		&& std::fabs(yawSettled.yawFeedback) < 0.0001f
		&& Near(yawSettled.steering, yawSettled.feedForward, 0.0001f)
		&& recovery.targetYaw == 0 && recovery.sideslip > 0
		&& recovery.sideslipFeedback > 0 && recovery.steering > 0
		&& Near(recoveryMirror.steering, -recovery.steering, 0.0001f)
		&& unsupported.correction == 0 && unsupported.steering == 0;
	bool invalid = ShapeMotorcycleRiderIntent(NAN, balanced) == 0
		&& MotorcycleRiderControl(transitionState, transitionParameters,
			NAN, 1.0f, 0.5175f, true, balanced).steering == 0;
	bool pass = endpoints && modes && transition && riderLoop && invalid;
	std::printf("motorcycle rider modes %.3f/%.3f/%.3f steer %.3f/%.3f transition %.4f target %.3f ff/yaw %.3f/%.3f recovery %.3f/%+.3f %s\n",
		balancedHalf, arcadeHalf, simHalf, directLeft, directRight,
		transitionDelta, tracking.targetYaw, tracking.feedForward,
		tracking.yawFeedback, recovery.sideslip, recovery.steering,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool HandlingPresetGate()
{
	HandlingPresetBundle arcade = ResolveHandlingPreset(kHandlingArcade);
	HandlingPresetBundle balanced = ResolveHandlingPreset(kHandlingBalanced);
	HandlingPresetBundle sim = ResolveHandlingPreset(kHandlingSim);
	HandlingPresetBundle invalid = ResolveHandlingPreset(99);
	StabilityPreset arcadeStability = ResolveStabilityPreset(kHandlingArcade);
	StabilityPreset balancedStability = ResolveStabilityPreset(kHandlingBalanced);
	StabilityPreset simStability = ResolveStabilityPreset(kHandlingSim);
	StabilityPreset invalidStability = ResolveStabilityPreset(99);
	bool identity = balanced.steeringInputRate == 1.0f
		&& balanced.steeringReturnRate == 1.0f
		&& balanced.steeringAuthority == 1.0f
		&& balanced.highSpeedInputRate == 1.0f
		&& balanced.tireResponse == 1.0f
		&& balanced.surfaceGrip == 1.0f
		&& balanced.tripThreshold == 1.0f
		&& balanced.recoveryChance == 1.0f
		&& balanced.recoveryDelay == 1.0f
		&& balanced.chassisBump == arcade.chassisBump;
	bool fallback = std::memcmp(&balanced, &invalid, sizeof(balanced)) == 0;
	bool ordered = arcade.steeringInputRate > balanced.steeringInputRate
		&& arcade.steeringReturnRate > balanced.steeringReturnRate
		&& arcade.steeringAuthority > balanced.steeringAuthority
		&& arcade.highSpeedInputRate > balanced.highSpeedInputRate
		&& arcade.tireResponse < balanced.tireResponse
		&& arcade.surfaceGrip > balanced.surfaceGrip
		&& arcade.tripThreshold > balanced.tripThreshold
		&& arcade.recoveryChance > balanced.recoveryChance
		&& arcade.recoveryDelay < balanced.recoveryDelay
		&& sim.steeringInputRate < balanced.steeringInputRate
		&& sim.steeringReturnRate < balanced.steeringReturnRate
		&& sim.steeringAuthority < balanced.steeringAuthority
		&& sim.highSpeedInputRate < balanced.highSpeedInputRate
		&& sim.tireResponse > balanced.tireResponse
		&& sim.surfaceGrip < balanced.surfaceGrip
		&& sim.tripThreshold < balanced.tripThreshold
		&& sim.recoveryChance < balanced.recoveryChance
		&& sim.recoveryDelay > balanced.recoveryDelay
		&& sim.chassisBump > balanced.chassisBump;
	bool stability = arcadeStability.armSideslip < balancedStability.armSideslip
		&& arcadeStability.counterSteerLimit > balancedStability.counterSteerLimit
		&& arcadeStability.maxBrake > balancedStability.maxBrake
		&& arcadeStability.minimumThrottle < balancedStability.minimumThrottle
		&& simStability.armSideslip == 0 && simStability.maxBrake == 0
		&& simStability.autoCounterSteer == 0
		&& std::memcmp(&balancedStability, &invalidStability,
			sizeof(balancedStability)) == 0;
	bool pass = identity && fallback && ordered && stability;
	std::printf("handling preset arcade %.2f/%.2f sim %.2f/%.2f identity %u fallback %u %s\n",
		arcade.steeringInputRate, arcade.surfaceGrip,
		sim.steeringInputRate, sim.surfaceGrip,
		identity ? 1 : 0, fallback ? 1 : 0, pass ? "PASS" : "FAIL");
	return pass;
}

static bool LateralGripGate()
{
	Parameters base;
	Parameters grippy = base;
	grippy.lateralGripScale = 1.15f;
	Result baseTurn = Run(kTurnLeft, 75, &base);
	Result grippyTurn = Run(kTurnLeft, 75, &grippy);
	Result grippyMirror = Run(kTurnRight, 75, &grippy);
	Result baseBrake = Run(kBrake, 75, &base);
	Result grippyBrake = Run(kBrake, 75, &grippy);
	Result baseLaunch = Run(kLaunch, 75, &base);
	Result grippyLaunch = Run(kLaunch, 75, &grippy);
	Result combined = Run(kCombined, 75, &grippy);
	ContactPatch parkingPatch;
	parkingPatch.supported = true;
	parkingPatch.capacity = 100.0f;
	parkingPatch.forceLong = 20.0f;
	parkingPatch.forceLat = 57.5f;
	float baseRoom = PatchLongRoom(parkingPatch, 1.0f, true);
	float grippyRoom = PatchLongRoom(parkingPatch, grippy.lateralGripScale, true);
	bool rates = true;
	Result reference = Run(kTurnLeft, 120, &grippy);
	const int testRates[] = { 30, 60, 75 };
	for (int rate : testRates)
		rates = rates && Matches(kTurnLeft, Run(kTurnLeft, rate, &grippy), reference);
	bool longitudinal = Near(grippyBrake.forward, baseBrake.forward, 0.0001f)
		&& Near(grippyBrake.distance, baseBrake.distance, 0.0001f)
		&& Near(grippyLaunch.forward, baseLaunch.forward, 0.0001f)
		&& Near(grippyLaunch.distance, baseLaunch.distance, 0.0001f);
	bool lateral = std::fabs(grippyTurn.yaw) > std::fabs(baseTurn.yaw) * 1.03f;
	bool mirror = Near(grippyTurn.forward, grippyMirror.forward, 0.01f)
		&& Near(grippyTurn.left, -grippyMirror.left, 0.01f)
		&& Near(grippyTurn.yaw, -grippyMirror.yaw, 0.01f);
	bool pass = Valid(baseTurn) && Valid(grippyTurn) && Valid(grippyMirror)
		&& Valid(baseBrake) && Valid(grippyBrake) && Valid(baseLaunch)
		&& Valid(grippyLaunch) && Valid(combined) && rates && longitudinal
		&& lateral && mirror && grippyRoom > baseRoom + 4.0f;
	std::printf("lateral grip   yaw %.3f->%.3f path %.2f->%.2f brake %.2f/%.2f launch %.2f/%.2f room %.1f->%.1f rates %u %s\n",
		baseTurn.yaw, grippyTurn.yaw, std::fabs(baseTurn.lateralDistance),
		std::fabs(grippyTurn.lateralDistance), baseBrake.distance, grippyBrake.distance,
		baseLaunch.forward, grippyLaunch.forward, baseRoom, grippyRoom,
		rates ? 1 : 0, pass ? "PASS" : "FAIL");
	return pass;
}

struct StabilityRun
{
	float forward = 0;
	float left = 0;
	float yaw = 0;
	float halfTime = 0;
	float alignedTime = 0;
	float maxBrake = 0;
	float minimumThrottle = 1.0f;
	float activeTime = 0;
	std::uint32_t bad = 0;
};

static StabilityRun RunStabilitySlide(std::uint32_t preset, int hz,
	bool mirror = false, bool controller = true, bool mild = false)
{
	Parameters p = HotrodProfile(true);
	p.lateralGripScale = 1.15f;
	State state;
	Reset(state, p);
	SeedSpeed(state, p, mild ? 18.0f : 17.0f, 3);
	if (!mild) {
		state.left = mirror ? 8.5f : -8.5f;
		state.yawRate = mirror ? -0.81f : 0.81f;
		state.loadAccelLat = mirror ? -9.0f : 9.0f;
		state.contactAccelerationLat = state.loadAccelLat;
		for (int w = 0; w < kPatchCount; w++)
			state.patch[w].relaxedLat = mirror ? -0.95f : 0.95f;
	}
	FrameInput input;
	input.drivetrain = true;
	input.integrate = true;
	input.engineOn = true;
	input.driveDirection = 1.0f;
	SetSupport(input, true);
	for (int w = 0; w < kPatchCount; w++) input.surfaceFriction[w] = 0.90f;
	StabilityState stability;
	StabilityPreset settings = ResolveStabilityPreset(preset);
	float steer = 0;
	float initialSide = std::fabs(state.left);
	float duration = mild ? 0.5f : 3.5f;
	float time = 0;
	float frame = 1.0f / hz;
	bool driverReleased = false;
	StabilityRun result;
	while (time < duration - 0.000001f) {
		input.dt = duration - time < frame ? duration - time : frame;
		float playerSteering = mild ? 0.20f : (mirror ? 1.0f : -1.0f);
		float currentBeta = std::atan2(state.left,
			std::fabs(state.forward) > 2.5f ? std::fabs(state.forward) : 2.5f);
		if (!mild && (std::fabs(currentBeta) < 0.08727f
			|| (mirror ? state.left < 0 : state.left > 0)))
			driverReleased = true;
		if (driverReleased) playerSteering = 0;
		SteeringEnvelope envelope = ResolveSteeringEnvelope(std::fabs(state.forward),
			0.72f * 1.15f, 0.85f * 1.15f, 8.0f, 25.0f, 0.22f);
		float limit = SpeedSensitiveSteeringLimit(std::fabs(state.forward),
			p.frontDistance + p.rearDistance, envelope.lateralG, 24.0f, 1.5f);
		if (controller) {
			StabilityInput stabilityInput;
			stabilityInput.dt = input.dt;
			stabilityInput.forward = state.forward;
			stabilityInput.left = state.left;
			stabilityInput.yawRate = state.yawRate;
			stabilityInput.steering = playerSteering * limit * 0.0174532925f;
			stabilityInput.playerSteering = playerSteering;
			stabilityInput.wheelbase = p.frontDistance + p.rearDistance;
			stabilityInput.throttle = 1.0f;
			stabilityInput.grounded = true;
			UpdateStabilityController(stability, settings, stabilityInput);
		}
		float effectiveSteering = Clamp(playerSteering + stability.steeringAssist,
			-1.0f, 1.0f);
		limit += stability.steeringLimit * 57.2957795f;
		if (limit > 24.0f) limit = 24.0f;
		steer = AdvanceDigitalSteering(steer, effectiveSteering,
			42.48f * envelope.inputRateScale * stability.steeringRate,
			83.78f, input.dt, limit);
		steer = Clamp(steer, -limit, limit);
		input.steering = steer * 0.0174532925f;
		input.throttle = stability.throttleScale;
		input.stabilityBrake = stability.brakeFraction;
		input.stabilityBrakePatch = stability.brakePatch;
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		if (stability.active) result.activeTime += input.dt;
		if (stability.brakeFraction > result.maxBrake)
			result.maxBrake = stability.brakeFraction;
		if (stability.throttleScale < result.minimumThrottle)
			result.minimumThrottle = stability.throttleScale;
		time += input.dt;
		if (!mild && result.halfTime == 0 && std::fabs(state.left) < initialSide * 0.5f)
			result.halfTime = time;
		float beta = std::atan2(state.left,
			std::fabs(state.forward) > 2.5f ? std::fabs(state.forward) : 2.5f);
		if (!mild && result.alignedTime == 0 && std::fabs(beta) < 0.08727f
			&& std::fabs(state.yawRate) < 0.25f)
			result.alignedTime = time;
	}
	result.forward = state.forward;
	result.left = state.left;
	result.yaw = state.yawRate;
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.powerCount + state.lateralSignCount;
	return result;
}

static bool StabilityControllerGate()
{
	StabilityRun disabled = RunStabilitySlide(kHandlingSim, 75, false, false);
	StabilityRun sim = RunStabilitySlide(kHandlingSim, 75);
	StabilityRun balanced = RunStabilitySlide(kHandlingBalanced, 75);
	StabilityRun arcade = RunStabilitySlide(kHandlingArcade, 75);
	StabilityRun mirror = RunStabilitySlide(kHandlingBalanced, 75, true);
	StabilityRun mildBase = RunStabilitySlide(kHandlingSim, 75, false, false, true);
	StabilityRun mildBalanced = RunStabilitySlide(kHandlingBalanced, 75, false, true, true);
	auto same = [](const StabilityRun& a, const StabilityRun& b) {
		return a.forward == b.forward && a.left == b.left && a.yaw == b.yaw
			&& a.halfTime == b.halfTime && a.alignedTime == b.alignedTime
			&& a.maxBrake == b.maxBrake && a.minimumThrottle == b.minimumThrottle
			&& a.activeTime == b.activeTime && a.bad == b.bad;
	};
	bool exactOff = same(disabled, sim);
	bool mildOff = same(mildBase, mildBalanced);
	bool rates = true;
	const int stabilityRates[] = { 30, 60, 75, 120 };
	for (int hz : stabilityRates) {
		StabilityRun result = RunStabilitySlide(kHandlingBalanced, hz);
		rates = rates && result.bad == 0
			&& Near(result.left, balanced.left, 0.15f)
			&& Near(result.yaw, balanced.yaw, 0.15f)
			&& std::fabs(result.halfTime - balanced.halfTime) < 0.12f;
	}
	bool recovery = balanced.halfTime > 0 && balanced.halfTime < disabled.halfTime
		&& arcade.halfTime > 0 && arcade.halfTime <= balanced.halfTime
		&& balanced.activeTime > 1.0f && balanced.maxBrake > 0.03f
		&& balanced.minimumThrottle < 0.80f
		&& std::fabs(balanced.left) < std::fabs(disabled.left)
		&& std::fabs(balanced.yaw) < std::fabs(disabled.yaw);
	bool mirrored = Near(balanced.forward, mirror.forward, 0.02f)
		&& Near(balanced.left, -mirror.left, 0.02f)
		&& Near(balanced.yaw, -mirror.yaw, 0.02f);
	StabilityState singleTrack;
	StabilityInput singleInput;
	singleInput.dt = 1.0f / 75.0f;
	singleInput.forward = 8.0f;
	singleInput.left = -4.0f;
	singleInput.yawRate = 0.50f;
	singleInput.steering = -0.08f;
	singleInput.playerSteering = -1.0f;
	singleInput.wheelbase = 1.4f;
	singleInput.throttle = 1.0f;
	singleInput.grounded = true;
	singleInput.singleTrack = true;
	for (int i = 0; i < 45; i++)
		UpdateStabilityController(singleTrack,
			ResolveStabilityPreset(kHandlingBalanced), singleInput);
	bool singleBackend = singleTrack.active && singleTrack.brakeFraction == 0
		&& singleTrack.brakePatch == kPatchCount
		&& singleTrack.throttleScale < 1.0f && singleTrack.steeringLimit > 0;
	singleInput.handbrake = 1.0f;
	UpdateStabilityController(singleTrack,
		ResolveStabilityPreset(kHandlingBalanced), singleInput);
	bool inhibited = !singleTrack.active && singleTrack.brakeFraction == 0
		&& singleTrack.steeringLimit == 0 && singleTrack.throttleScale == 1.0f;
	bool pass = exactOff && mildOff && rates && recovery && mirrored
		&& singleBackend && inhibited
		&& disabled.bad == 0 && sim.bad == 0 && balanced.bad == 0
		&& arcade.bad == 0 && mirror.bad == 0;
	std::printf("stability      sim %.2f/%.2f bal %.2f/%.2f arc %.2f/%.2f half %.2f/%.2f/%.2f align %.2f/%.2f/%.2f active %.2f brake %.2f throttle %.2f mild %.2f/%.2f/%.2f exact %u/%u rates %u mirror %u single %u inhibit %u %s\n",
		disabled.left, disabled.yaw, balanced.left, balanced.yaw,
		arcade.left, arcade.yaw, disabled.halfTime, balanced.halfTime,
		arcade.halfTime, disabled.alignedTime, balanced.alignedTime,
		arcade.alignedTime, balanced.activeTime, balanced.maxBrake,
		balanced.minimumThrottle, mildBalanced.left, mildBalanced.yaw,
		mildBalanced.activeTime, exactOff ? 1 : 0, mildOff ? 1 : 0,
		rates ? 1 : 0, mirrored ? 1 : 0, singleBackend ? 1 : 0,
		inhibited ? 1 : 0, pass ? "PASS" : "FAIL");
	return pass;
}

struct StabilityKeyRun {
	float held = 0;
	float against = 0;
	float over = 0;
	float yaw = 0;
	std::uint32_t bad = 0;
};

//a hard keyboard turn, then no key, then the opposite key
static StabilityKeyRun RunStabilityKeys(std::uint32_t preset, int hz, float speed)
{
	Parameters p = HotrodProfile(true);
	State state;
	Reset(state, p);
	SeedSpeed(state, p, speed, 2);
	FrameInput input;
	input.drivetrain = true;
	input.integrate = true;
	input.engineOn = true;
	input.driveDirection = 1.0f;
	SetSupport(input, true);
	for (int w = 0; w < kPatchCount; w++) input.surfaceFriction[w] = 0.90f;
	StabilityState stability;
	StabilityPreset settings = ResolveStabilityPreset(preset);
	float steer = 0;
	float time = 0;
	StabilityKeyRun result;
	while (time < 9.0f) {
		input.dt = 1.0f / hz;
		float playerSteering = time < 2.5f ? 1.0f : (time < 5.0f ? 0.0f : -1.0f);
		SteeringEnvelope envelope = ResolveSteeringEnvelope(std::fabs(state.forward),
			0.72f, 0.85f, 8.0f, 25.0f, 0.22f);
		float limit = SpeedSensitiveSteeringLimit(std::fabs(state.forward),
			p.frontDistance + p.rearDistance, envelope.lateralG, 24.0f, 1.5f);
		StabilityInput stabilityInput;
		stabilityInput.dt = input.dt;
		stabilityInput.forward = state.forward;
		stabilityInput.left = state.left;
		stabilityInput.yawRate = state.yawRate;
		stabilityInput.steering = playerSteering * limit * 0.0174532925f;
		stabilityInput.playerSteering = playerSteering;
		stabilityInput.wheelbase = p.frontDistance + p.rearDistance;
		stabilityInput.throttle = 1.0f;
		stabilityInput.grounded = true;
		UpdateStabilityController(stability, settings, stabilityInput);
		float effectiveSteering = Clamp(playerSteering + stability.steeringAssist,
			-1.0f, 1.0f);
		float speedLimit = limit;
		limit += stability.steeringLimit * 57.2957795f;
		if (limit > 24.0f) limit = 24.0f;
		steer = AdvanceDigitalSteering(steer, effectiveSteering,
			42.48f * envelope.inputRateScale * stability.steeringRate,
			83.78f, input.dt, limit);
		steer = Clamp(steer, -limit, limit);
		if (playerSteering > 0 && steer > speedLimit + 0.05f) result.over += input.dt;
		input.steering = steer * 0.0174532925f;
		input.throttle = stability.throttleScale;
		input.stabilityBrake = stability.brakeFraction;
		input.stabilityBrakePatch = stability.brakePatch;
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		time += input.dt;
		if (time > 3.0f && time <= 5.0f && std::fabs(steer) > 12.0f) result.held += input.dt;
		if (time > 5.5f && steer > 2.0f) result.against += input.dt;
	}
	result.yaw = state.yawRate;
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.powerCount + state.lateralSignCount;
	return result;
}

static bool StabilityKeyGate()
{
	float held = 0, against = 0, over = 0;
	std::uint32_t wrong = 0, bad = 0, runs = 0;
	const std::uint32_t presets[] = {kHandlingArcade, kHandlingBalanced};
	const int keyRates[] = {30, 60, 120};
	for (std::uint32_t preset : presets)
		for (int hz : keyRates)
			for (float speed = 5.5f; speed < 22.5f; speed += 1.5f) {
				StabilityKeyRun run = RunStabilityKeys(preset, hz, speed);
				if (run.held > held) held = run.held;
				if (run.against > against) against = run.against;
				if (run.over > over) over = run.over;
				if (run.yaw > 0.05f) wrong++;
				bad += run.bad;
				runs++;
			}
	bool pass = held == 0 && against == 0 && over == 0 && wrong == 0 && bad == 0;
	std::printf("stability keys runs %u lock with no key %.2f against the key %.2f turn-in past the speed limit %.2f wrong way %u bad %u %s\n",
		runs, held, against, over, wrong, bad, pass ? "PASS" : "FAIL");
	return pass;
}

struct WheelchairSteeringRun
{
	float yawAtOneSecond = 0;
	float yawAtRelease = 0;
	float yawSettled = 0;
	float targetYaw = 0;
	float maxAccelerationLat = 0;
	float maxMoment = 0;
	float casterLeft = 0;
	float casterRight = 0;
	std::uint32_t bad = 0;
};

static Parameters WheelchairParameters()
{
	Parameters p;
	p.differentialSteering = true;
	p.mass = 120.0f;
	p.frontDistance = 25.305f / 70.0f;
	p.rearDistance = 10.5f / 70.0f;
	p.halfTrack = 24.152f / 70.0f;
	p.cgHeight = 18.0f / 70.0f;
	p.inertiaScale = 6.5f;
	p.wheelRadiusF = 7.938f / 70.0f;
	p.wheelRadiusR = 28.0f / 70.0f;
	p.cornerStiffnessF = 5500.0f;
	p.cornerStiffnessR = 6500.0f;
	p.friction = 1.20f;
	p.rollingResistance = 0;
	p.aeroDrag = 0;
	p.differentialYawRateLow = 66.0f * 0.0174532925f;
	p.differentialYawRateHigh = 28.0f * 0.0174532925f;
	p.differentialYawFadeSpeed = 8.0f;
	p.differentialYawAcceleration = 85.0f * 0.0174532925f;
	return p;
}

static WheelchairSteeringRun RunWheelchairSteering(int hz, float speed)
{
	Parameters p = WheelchairParameters();
	State state;
	Reset(state, p);
	state.forward = speed;
	FrameInput input;
	input.prescribedLongitudinal = true;
	input.integrate = true;
	SetSupport(input, true);
	float frame = 1.0f / hz;
	WheelchairSteeringRun result;
	for (float time = 0; time < 3.0f - 0.000001f; time += frame) {
		input.dt = frame;
		input.differentialSteering = time < 1.5f ? 1.0f : 0;
		if (!StepFrame(state, p, input)) result.bad++;
		if (time < 1.0f && time + frame >= 1.0f) {
			result.yawAtOneSecond = state.yawRate;
			result.casterLeft = state.patch[0].steer;
			result.casterRight = state.patch[1].steer;
		}
		if (time < 1.5f && time + frame >= 1.5f) result.yawAtRelease = state.yawRate;
		float acceleration = std::fabs(state.accelerationLat);
		if (acceleration > result.maxAccelerationLat) result.maxAccelerationLat = acceleration;
		float moment = std::fabs(state.differentialYawMoment);
		if (moment > result.maxMoment) result.maxMoment = moment;
		if (time < 1.0f) result.targetYaw = state.differentialTargetYaw;
	}
	result.yawSettled = state.yawRate;
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.powerCount + state.lateralSignCount;
	return result;
}

static bool DifferentialSteeringIsolation(const Parameters& base)
{
	Parameters changed = base;
	changed.differentialYawRateLow = 1.5f;
	changed.differentialYawRateHigh = 0.05f;
	changed.differentialYawAcceleration = 3.0f;
	State first, second;
	Reset(first, base);
	first.forward = 4.0f;
	second = first;
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.steering = 0.12f;
	input.differentialSteering = 1.0f;
	input.prescribedLongitudinal = true;
	input.integrate = true;
	SetSupport(input, true);
	for (int frame = 0; frame < 150; frame++) {
		if (!StepFrame(first, base, input) || !StepFrame(second, changed, input))
			return false;
	}
	return std::memcmp(&first, &second, sizeof(State)) == 0;
}

static bool WheelchairSteeringGate()
{
	WheelchairSteeringRun low = RunWheelchairSteering(75, 1.5f);
	WheelchairSteeringRun high = RunWheelchairSteering(75, 6.0f);
	bool rates = true;
	const int testRates[] = { 30, 60, 75, 120 };
	for (int hz : testRates) {
		WheelchairSteeringRun result = RunWheelchairSteering(hz, 3.0f);
		WheelchairSteeringRun reference = RunWheelchairSteering(120, 3.0f);
		rates = rates && result.bad == 0
			&& Near(result.yawAtOneSecond, reference.yawAtOneSecond, 0.10f)
			&& Near(result.yawSettled, reference.yawSettled, 0.12f);
	}
	Parameters bicycle;
	bicycle.bicycle = true;
	bicycle.mass = 95.0f;
	bicycle.halfTrack = 0;
	Parameters skateboard = bicycle;
	skateboard.mass = 20.0f;
	skateboard.frontDistance = skateboard.rearDistance = 14.585f / 70.0f;
	bool isolated = DifferentialSteeringIsolation(bicycle)
		&& DifferentialSteeringIsolation(skateboard);
	float maxMoment = YawInertia(WheelchairParameters())
		* WheelchairParameters().differentialYawAcceleration;
	bool bounded = low.yawAtOneSecond > 0.15f
		&& low.yawAtOneSecond < WheelchairParameters().differentialYawRateLow * 1.05f
		&& high.yawAtOneSecond > 0.05f
		&& high.yawAtOneSecond < low.yawAtOneSecond * 0.65f
		&& low.maxAccelerationLat < 2.5f && high.maxAccelerationLat < 2.5f
		&& low.maxMoment <= maxMoment * 1.001f && high.maxMoment <= maxMoment * 1.001f;
	bool settles = std::fabs(low.yawSettled) < std::fabs(low.yawAtRelease) * 0.20f
		&& std::fabs(high.yawSettled) < std::fabs(high.yawAtRelease) * 0.20f;
	bool casters = std::fabs(low.casterLeft) <= WheelchairParameters().differentialCasterLimit
		&& std::fabs(low.casterRight) <= WheelchairParameters().differentialCasterLimit;
	bool pass = rates && isolated && bounded && settles && casters
		&& low.bad == 0 && high.bad == 0;
	std::printf("wheelchair steer low %.3f/%.3f/%.3f high %.3f/%.3f/%.3f target %.3f/%.3f lat %.2f/%.2f moment %.1f/%.1f caster %.2f/%.2f rates %u isolated %u %s\n",
		low.yawAtOneSecond, low.yawAtRelease, low.yawSettled,
		high.yawAtOneSecond, high.yawAtRelease, high.yawSettled,
		low.targetYaw, high.targetYaw, low.maxAccelerationLat,
		high.maxAccelerationLat, low.maxMoment, high.maxMoment,
		low.casterLeft, low.casterRight, rates ? 1 : 0, isolated ? 1 : 0,
		pass ? "PASS" : "FAIL");
	return pass;
}

static bool CoastGovernorGate()
{
	float disabled = CoastGovernorBrake(6.0f, 4.0f, 0, 0.20f, 0, 0, 1.5f);
	float flat = CoastGovernorBrake(6.0f, 0, 0, 0.20f, 0, 5.0f, 1.5f);
	float powered = CoastGovernorBrake(6.0f, 4.0f, 0.50f, 0.20f, 0, 5.0f, 1.5f);
	float below = CoastGovernorBrake(4.5f, 4.0f, 0, 0.20f, 0, 5.0f, 1.5f);
	float governed = CoastGovernorBrake(5.5f, 4.0f, 0, 0.20f, 0, 5.0f, 1.5f);
	float existing = CoastGovernorBrake(5.2f, 4.0f, 0, 0.90f, 0, 5.0f, 1.5f);
	bool pass = disabled == 0.20f && flat == 0.20f && powered == 0.20f
		&& below == 0.20f && Near(governed, 0.75f, 0.0001f)
		&& existing == 0.90f;
	std::printf("coast governor %.2f disabled %.2f flat %.2f power %.2f below %.2f existing %.2f %s\n",
		governed, disabled, flat, powered, below, existing, pass ? "PASS" : "FAIL");
	return pass;
}

static bool SubstepTelemetryGate()
{
	Parameters p;
	State state;
	Reset(state, p);
	FrameInput input;
	SetSupport(input, true);
	input.dt = 1.0f / 60.0f;
	bool first = StepFrame(state, p, input) && state.lastSubsteps == 2;
	input.dt = 0.1f;
	bool capped = StepFrame(state, p, input) && state.lastSubsteps == 8;
	input.dt = 0.001f;
	bool minimum = StepFrame(state, p, input) && state.lastSubsteps == 1;
	bool pass = first && capped && minimum;
	std::printf("substep telemetry %u max %u %s\n", state.lastSubsteps,
		state.maxSubsteps, pass ? "PASS" : "FAIL");
	return pass;
}

int main()
{
	const int rates[] = { 30, 60, 75, 120 };
	const Scenario scenarios[] = { kLaunch, kBrake, kTurnLeft, kCombined, kAirborne };
	bool pass = true;
	for (Scenario scenario : scenarios) {
		Result reference = Run(scenario, 120);
		for (int rate : rates) {
			Result result = Run(scenario, rate);
			bool ok = Matches(scenario, result, reference);
			std::printf("%-8s %3dHz u %8.3f v %8.3f r %8.4f x %8.3f y %8.3f E %10.1f loadErr %.3f use %.3f bad %u %s\n",
				Name(scenario), rate, result.forward, result.left, result.yaw,
				result.distance, result.lateralDistance, result.energy,
				result.maxLoadError, result.maxUtil, result.bad, ok ? "PASS" : "FAIL");
			if (!ok) pass = false;
		}
	}
	Result left = Run(kTurnLeft, 75);
	Result right = Run(kTurnRight, 75);
	bool mirror = Near(left.forward, right.forward, 0.01f)
		&& Near(left.left, -right.left, 0.01f)
		&& Near(left.yaw, -right.yaw, 0.01f)
		&& Near(left.lateralDistance, -right.lateralDistance, 0.01f)
		&& left.bad == 0 && right.bad == 0;
	std::printf("mirror    75Hz u %.3f/%.3f v %.3f/%.3f r %.4f/%.4f y %.3f/%.3f %s\n",
		left.forward, right.forward, left.left, right.left, left.yaw, right.yaw,
		left.lateralDistance, right.lateralDistance, mirror ? "PASS" : "FAIL");
	if (!mirror) pass = false;
	if (!ContactGate()) pass = false;
	if (!PartialContactLoadCouplingGate()) pass = false;
	if (!SubstepTelemetryGate()) pass = false;
	if (!ContactReleaseGraceGate()) pass = false;
	if (!DrivetrainRates()) pass = false;
	if (!DifferentialGate()) pass = false;
	if (!EngineBrakeGate()) pass = false;
	if (!HotrodGradeGate()) pass = false;
	if (!HotrodProfileGate()) pass = false;
	if (!BuggyProfileGate()) pass = false;
	if (!DrivetrainContractGate()) pass = false;
	if (!AirborneDrivetrainIsolationGate()) pass = false;
	if (!AdaptiveDownshiftGate()) pass = false;
	if (!GradeProjectionGate()) pass = false;
	if (!PlaneContactGate()) pass = false;
	if (!RigidDeckCalibrationGate()) pass = false;
	if (!OneBodyRideCalibrationGate()) pass = false;
	if (!PlaneCarrierGate()) pass = false;
	if (!LandingContactGateTest()) pass = false;
	if (!ClearAirReachGate()) pass = false;
	if (!SurfaceNormalSpeedGate()) pass = false;
	if (!BodyAttitudeGate()) pass = false;
	if (!ContinuousFallTimerGate()) pass = false;
	if (!LandingImpulseGate()) pass = false;
	if (!LandingResponseGate()) pass = false;
	if (!TumbleDamageGate()) pass = false;
	if (!AirborneAttitudeGate()) pass = false;
	if (!AirborneContactGateTest()) pass = false;
	if (!AirbornePresentationGate()) pass = false;
	if (!GroundedPitchGate()) pass = false;
	if (!MeasuredGroundLiftGate()) pass = false;
	if (!RecoveryGroundGate()) pass = false;
	if (!TandemBogieGate()) pass = false;
	if (!SupportHullGate()) pass = false;
	if (!RolloverRecoveryGate()) pass = false;
	if (!SteeringInputGate()) pass = false;
	if (!WallPairGate()) pass = false;
	if (!WallEnvelopeGate()) pass = false;
	if (!PlanarImpactGate()) pass = false;
	if (!PlanarBodyImpactGate()) pass = false;
	if (!SlipPowerGate()) pass = false;
	if (!CarTractionGate()) pass = false;
	if (!SprungSettleGate()) pass = false;
	if (!SprungCalibrationGate()) pass = false;
	if (!SprungConservationGate()) pass = false;
	if (!SprungStopAndParityGate()) pass = false;
	if (!WallContactGate()) pass = false;
	if (!SuspensionLoadGate()) pass = false;
	if (!SuspensionAxleContractGate()) pass = false;
	if (!SplitSurfaceGate()) pass = false;
	if (!SurfaceHysteresisGate()) pass = false;
	if (!AnalogueControlGate()) pass = false;
	if (!ContactReturnGate()) pass = false;
	if (!ParkingGate()) pass = false;
	if (!ParkingRequestGate()) pass = false;
	if (!MassAuthorityGate()) pass = false;
	if (!HillWeightGate()) pass = false;
	if (!BicycleModeGate()) pass = false;
	if (!BicycleBalanceSteeringGate()) pass = false;
	if (!SingleTrackLeanGate()) pass = false;
	if (!MotorcycleModeGate()) pass = false;
	if (!MotorcyclePhysicsGate()) pass = false;
	if (!MotorcycleContactControlGate()) pass = false;
	if (!MotorcycleReversalGate()) pass = false;
	if (!MotorcycleLandingControlGate()) pass = false;
	if (!MotorcycleIntentGate()) pass = false;
	if (!HandlingPresetGate()) pass = false;
	if (!LateralGripGate()) pass = false;
	if (!StabilityControllerGate()) pass = false;
	if (!StabilityKeyGate()) pass = false;
	if (!WheelchairSteeringGate()) pass = false;
	if (!CoastGovernorGate()) pass = false;
	return pass ? 0 : 1;
}
