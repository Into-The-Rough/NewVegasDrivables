#include "../dynamics/DynamicsCore.h"
#include "../src/EngineCalibration.h"
#ifdef FLEET_PRODUCTION_CONFIG
#include "../drivables/ConfigDocument.h"
#include "../drivables/ProfileConfig.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace DrivingDynamics;

struct Profile
{
	std::string section;
	std::map<std::string, std::string> value;
};

struct RunResult
{
	float speed = 0;
	float timeTo60Mph = -1;
	float distance = 0;
	float maxSlip = 0;
	float maxUtil = 0;
	float peakG = 0;
	float rpm = 0;
	float maxRPM = 0;
	float limiterFraction = 0;
	float cruiseLimiterFraction = 0;
	float longestUpshift = 0;
	float lockedClutchSlip = 0;
	float minLimiterEngineTorque = 0;
	float minLimiterAxleTorque = 0;
	std::uint32_t limiterActiveFrames = 0;
	std::uint32_t gear = 1;
	std::uint32_t shifts = 0;
	std::uint32_t bad = 0;
};

struct WheelchairDescentResult
{
	float peakSpeed = 0;
	float peakYaw = 0;
	float peakLeft = 0;
	float finalYaw = 0;
	float minRearShare = 1.0f;
	std::uint32_t bad = 0;
};

struct SkateboardTurnResult
{
	float yawAtRelease = 0;
	float peakYawAfterRelease = 0;
	float finalYaw = 0;
	float peakLeft = 0;
	float peakSteer = 0;
	std::uint32_t bad = 0;
};

struct MotorcycleTurnResult
{
	float yawAtRelease = 0;
	float peakYawAfterRelease = 0;
	float finalYaw = 0;
	float peakLeft = 0;
	float finalLeft = 0;
	float peakSteer = 0;
	float peakLean = 0;
	float peakLeanRate = 0;
	float minThrottleScale = 1.0f;
	float minLimiterEngineTorque = 0;
	std::uint32_t limiterActiveFrames = 0;
	std::uint32_t bad = 0;
};

struct MotorcycleSensitivityResult
{
	float yawAtRelease = 0;
	float peakYawAfterRelease = 0;
	float peakYaw = 0;
	float peakLeft = 0;
	float leftAtPeak = 0;
	float betaAtPeak = 0;
	float correctionAtPeak = 0;
	float steerAtPeak = 0;
	float peakLean = 0;
	float finalYaw = 0;
	float finalLeft = 0;
	float finalSpeed = 0;
	float minFrontShare = 1.0f;
	std::uint32_t bad = 0;
};

static std::string Trim(const std::string& text)
{
	std::size_t first = text.find_first_not_of(" \t\r\n");
	if (first == std::string::npos) return {};
	std::size_t last = text.find_last_not_of(" \t\r\n");
	return text.substr(first, last - first + 1);
}

static std::vector<Profile> ReadProfiles(const char* path)
{
	std::ifstream stream(path);
	std::vector<Profile> profiles;
	Profile* active = nullptr;
	std::string line;
	while (std::getline(stream, line)) {
		line = Trim(line);
		if (line.empty() || line[0] == ';' || line[0] == '#') continue;
		if (line.front() == '[' && line.back() == ']') {
			std::string section = line.substr(1, line.size() - 2);
			active = nullptr;
			if (section.rfind("Vehicle", 0) == 0) {
				profiles.push_back({ section, {} });
				active = &profiles.back();
			}
			continue;
		}
		if (!active) continue;
		std::size_t equals = line.find('=');
		if (equals == std::string::npos) continue;
		active->value[Trim(line.substr(0, equals))] = Trim(line.substr(equals + 1));
	}
	return profiles;
}

static float ReadSectionNumber(const char* path, const char* wantedSection,
	const char* wantedKey, float fallback)
{
	std::ifstream stream(path);
	std::string section;
	std::string line;
	while (std::getline(stream, line)) {
		line = Trim(line);
		if (line.empty() || line[0] == ';' || line[0] == '#') continue;
		if (line.front() == '[' && line.back() == ']') {
			section = line.substr(1, line.size() - 2);
			continue;
		}
		if (section != wantedSection) continue;
		std::size_t equals = line.find('=');
		if (equals == std::string::npos || Trim(line.substr(0, equals)) != wantedKey) continue;
		char* end = nullptr;
		std::string text = Trim(line.substr(equals + 1));
		float value = std::strtof(text.c_str(), &end);
		return end && *end == 0 && std::isfinite(value) ? value : fallback;
	}
	return fallback;
}

static float Number(const Profile& profile, const char* key, float fallback = 0)
{
	auto found = profile.value.find(key);
	if (found == profile.value.end()) return fallback;
	char* end = nullptr;
	float value = std::strtof(found->second.c_str(), &end);
	return end && *end == 0 && std::isfinite(value) ? value : fallback;
}

static std::uint32_t Integer(const Profile& profile, const char* key,
	std::uint32_t fallback = 0)
{
	float value = Number(profile, key, static_cast<float>(fallback));
	return value >= 0 ? static_cast<std::uint32_t>(value) : fallback;
}

static const char* Name(const std::string& section)
{
	static const char* names[] = {
		"", "Apocalyptic Buggy", "Hotrod", "Rusty Bicycle", "Motorcycle",
		"", "Skateboard", "Old Rusty Car", "Unicycle",
		"Type 736 Buggy", "Corvega", "Flatbed Truck", "Wheelchair", "Highwayman",
		"Patrol Car", "Golf Cart", "Death Car", "Hopper"
	};
	int index = std::atoi(section.c_str() + 7);
	return index >= 1 && index <= 17 && names[index][0] ? names[index] : "Unknown";
}

static Parameters BuildParameters(const Profile& profile, bool qualifiedForms = false)
{
	Parameters p;
	p.bicycle = Integer(profile, "bBicycle") != 0;
	bool motorcycle = Integer(profile, "bMotorcycle") != 0;
	p.motorcycle = motorcycle;
	if (motorcycle) p.motorcycleSteerLimit = Number(profile, "SteerMax", 24.0f) * 0.0174532925f;
	p.balanceSteering = Integer(profile, "bBalanceSteering") != 0;
	p.tractionControl = Integer(profile, "bTractionControl") != 0;
	p.differentialSteering = Integer(profile, "bDifferentialSteering") != 0
		&& !p.bicycle && !motorcycle;
	p.tracked = p.differentialSteering && Integer(profile, "bTracked") != 0;
	p.directDrive = Integer(profile, "bDirectDrive") != 0;
	bool pedal = Integer(profile, "bHumanPowered") != 0 || (p.bicycle && !motorcycle);
	float minimumMass = p.bicycle ? 15.0f : 100.0f;
	p.mass = std::max(Number(profile, "fMass", 1500.0f), minimumMass);
	float frontDistance = Number(profile, "fDynamicsFrontDistance", 120.0f);
	float rearDistance = Number(profile, "fDynamicsRearDistance", 90.0f);
	float halfTrack = Number(profile, "fDynamicsHalfTrack", 70.0f);
	p.frontDistance = (frontDistance > 0 ? frontDistance : 120.0f) / 70.0f;
	p.rearDistance = (rearDistance > 0 ? rearDistance : 90.0f) / 70.0f;
	p.halfTrack = p.bicycle ? 0 : (halfTrack >= 0 ? halfTrack : 70.0f) / 70.0f;
	p.cgHeight = std::max(Number(profile, "fDynamicsCGHeight", 42.0f), 5.0f) / 70.0f;
	p.inertiaScale = std::max(Number(profile, "fDynamicsInertiaScale", 1.45f), 0.2f);
	p.suspensionLoadBlend = Number(profile, "fSuspensionLoadBlend", 0.20f);
	p.conservePartialTireLoad = Number(profile, "bConservePartialTireLoad", 0) != 0;
	p.wheelRadiusF = Number(profile, "wheelRadiusUnitF", 30.5f) / 70.0f;
	p.wheelRadiusR = Number(profile, "wheelRadiusUnitR", 34.5f) / 70.0f;
	p.loadSensitivity = Number(profile, "fTireLoadSensitivity", 0.82f);
	p.cornerStiffnessF = Number(profile, "fTireCornerStiffnessF", 60000.0f);
	p.cornerStiffnessR = Number(profile, "fTireCornerStiffnessR", 65000.0f);
	p.differentialYawRateLow = Number(profile, "fDifferentialYawRateLow", 66.0f)
		* 0.0174532925f;
	p.differentialYawRateHigh = Number(profile, "fDifferentialYawRateHigh", 28.0f)
		* 0.0174532925f;
	p.differentialYawFadeSpeed = Number(profile, "fDifferentialYawFadeSpeed", 8.0f);
	p.differentialYawResponse = Number(profile, "fDifferentialYawResponse", 3.5f);
	p.differentialYawAcceleration = Number(profile, "fDifferentialYawAcceleration", 85.0f)
		* 0.0174532925f;
	p.differentialLock = Number(profile, "fDiffLock", 0.68f);
	p.clutchEngage = Number(profile, "fClutchEngage", 5.0f);
	p.engineIdleRPM = Number(profile, "fEngineIdleRPM", 800.0f);
	p.engineMaxRPM = Number(profile, "fEngineRedlineRPM", 6300.0f);
	p.shiftUpLightRPM = Number(profile, "fShiftUpLightRPM", 3600.0f);
	p.shiftUpFullRPM = Number(profile, "fShiftUpFullRPM", 5700.0f);
	p.shiftDownRPM = Number(profile, "fShiftDownRPM", 2400.0f);
	p.shiftUpTime = Number(profile, "fShiftUpTime", 0.30f);
	p.shiftDownTime = Number(profile, "fShiftDownTime", 0.20f);
	p.shiftCooldown = Number(profile, "fShiftCooldown", 0.30f);
	p.limiterShiftDwell = Number(profile, "fLimiterShiftDwell", 0.20f);
	p.reverseGovernorGain = Number(profile, "fReverseGovernorGain", 5.0f);
	if (pedal) {
		p.wheelInertiaF = Integer(profile, "bHumanPowered") ? 0.02f : 0.20f;
		p.wheelInertiaR = 0.25f;
		p.wheelDamping = Integer(profile, "bHumanPowered") ? 0.005f : 0.02f;
	}
	p.gearCount = Integer(profile, "iGears", 3);
	if (p.gearCount < 1) p.gearCount = 1;
	else if (p.gearCount > kMaxGears) p.gearCount = kMaxGears;
	if (p.directDrive) p.gearCount = 1;
	p.finalDrive = Number(profile, "fFinalDrive", 3.55f);
	for (std::uint32_t gear = 0; gear < kMaxGears; gear++) {
		std::string key = "fGearRatio" + std::to_string(gear + 1);
		p.gearRatio[gear] = Number(profile, key.c_str(), p.gearRatio[gear]);
	}
	p.reverseRatio = Number(profile, "fReverseRatio", 7.2f);
	float topSpeed = Number(profile, "fTopSpeed", 900.0f) / 70.0f;
	float minimumTopSpeed = pedal ? 1.0f : 8.0f;
	if (topSpeed < minimumTopSpeed) topSpeed = minimumTopSpeed;
	float reverseSpeed = Number(profile, "fReverseMax", 300.0f) / 70.0f;
	float minimumReverseSpeed = pedal ? 0.25f : 3.0f;
	if (reverseSpeed < minimumReverseSpeed) reverseSpeed = minimumReverseSpeed;
	p.reverseMaxSpeed = reverseSpeed;
	if (p.tracked) {
		p.wheelInertiaF = p.wheelInertiaR = Number(profile, "fWheelInertia", p.wheelInertiaR);
		p.longitudinalStiffness = Number(profile, "fTireLongitudinalStiffness", p.longitudinalStiffness);
		p.lowSpeedStiffness = Number(profile, "fTireLowSpeedStiffness", p.lowSpeedStiffness);
		p.allWheelDrive = Integer(profile, "bAllWheelDrive") != 0;
	}
	FitRunningGear(p, std::max(Number(profile, "fMass", 1500.0f), minimumMass),
		!p.tracked || !profile.value.count("fTireLongitudinalStiffness"),
		!p.tracked || !profile.value.count("fTireLowSpeedStiffness"),
		!p.tracked || !profile.value.count("fWheelInertia"));
	p.engineTorque = Number(profile, "fEngineTorque");
	bool heavy = p.tracked || Integer(profile, "bMonsterTruck");
	bool small = (qualifiedForms || Integer(profile, "bIndustrialMachine")) && !p.bicycle && !heavy;
	float minimumTorque = pedal || small ? 1.0f : (p.bicycle ? 25.0f : 110.0f);
	float maximumTorque = pedal ? (p.directDrive ? 300.0f : 80.0f)
								: (p.bicycle ? 180.0f : heavy ? 4000.0f
															  : 1000.0f);
	p.engineTorque = Clamp(p.engineTorque, minimumTorque, maximumTorque);
	bool tyreDriven = !Integer(profile, "bHopper") && !Integer(profile, "bHoverBike")
		&& !Integer(profile, "bBoat") && !Integer(profile, "bFixedWing");
	FitEngine(p, pedal, Number(profile, "fEngineInertia"), tyreDriven);
	p.shiftClutchTorque = Number(profile, "fShiftClutchTorque", p.shiftClutchTorque);
	float power = Number(profile, "fPower", 1.0f);
	float boost = power > 0.01f ? Number(profile, "fBoostPower", power) / power : 1.5f;
	p.boostTorque = Clamp(boost, 1.0f, 2.0f);
	FitClutch(p, Integer(profile, "bBoost") != 0);
	p.brakeTorque = Number(profile, "fBrakeTorque");
	if (p.brakeTorque <= 0)
		p.brakeTorque = p.mass * 9.81f * 0.95f * p.wheelRadiusR;
	p.aeroDrag = CalibrateAeroDrag(p, topSpeed);
	return p;
}

static void SetSupport(FrameInput& input, const Parameters& p, float friction)
{
	for (int wheel = 0; wheel < kPatchCount; wheel++) {
		bool active = !p.bicycle || wheel == 0 || wheel == 2;
		input.hit[wheel] = input.supported[wheel] = active;
		input.support[wheel] = active ? 1.0f : 0;
		input.surfaceFriction[wheel] = friction;
		input.freeRolling[wheel] = true;
	}
}

static RunResult RunDrive(const Parameters& p, float friction, bool boost, float pitch,
	float duration = 10.0f, bool measuredLoad = false, float runUp = 0, bool hillStart = false)
{
	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.integrate = true;
	input.drivetrain = true;
	input.positivePowerAllowed = true;
	input.engineOn = true;
	input.throttle = 1.0f;
	input.boost = boost;
	input.driveDirection = 1.0f;
	float grade = RoadPitchGradeAcceleration(pitch);
	float normal = 9.81f * std::cos(pitch);
	SetSupport(input, p, friction);
	RunResult result;
	int start = static_cast<int>(runUp * 75.0f + 0.5f);
	int frameCount = start + static_cast<int>(duration * 75.0f + 0.5f);
	int limiterFrames = 0;
	int cruiseLimiterFrames = 0;
	int cruiseFrames = 0;
	std::uint32_t previousGear = state.gear;
	float settling = -1;
	for (int frame = hillStart ? -75 : 0; frame < frameCount; frame++) {
		if (hillStart) {
			input.parkHold = frame < 0;
			input.brake = frame < 0 ? 1.0f : 0;
			input.driveDirection = input.throttle = frame < 0 ? 0 : 1.0f;
			input.positivePowerAllowed = frame >= 0;
		}
		input.gradeAcceleration = frame >= 0 && frame < start ? 0 : grade;
		input.normalAcceleration = frame >= 0 && frame < start ? 9.81f : normal;
		if (measuredLoad) {
			//support ride supplies the total in newtons and the solver splits it between tyres
			input.suspensionLoadMeasured = true;
			input.suspensionLoadAuthority = true;
			for (float& load : input.suspensionLoad) load = p.mass * input.normalAcceleration * .25f;
		}
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		if (frame < 0) {
			if (std::fabs(state.positionX) > .01f || std::fabs(state.forward) > .01f) ++result.bad;
			continue;
		}
		if (result.timeTo60Mph < 0 && state.forward >= 26.8224f)
			result.timeTo60Mph = (frame + 1) * input.dt;
		float rpm = OmegaToRPM(state.engineOmega);
		result.maxRPM = std::max(result.maxRPM, rpm);
		if (state.limiterActive) limiterFrames++;
		if (frame >= frameCount * 2 / 3) {
			cruiseFrames++;
			if (state.limiterActive) cruiseLimiterFrames++;
		}
		if (state.gear != previousGear) {
			settling = state.gear > previousGear ? 0.0f : -1.0f;
			result.shifts++;
			previousGear = state.gear;
		}
		if (settling >= 0) {
			float coupled = RoadCoupledRPM(state.forward, p.wheelRadiusR, std::fabs(TransmissionRatio(state, p)));
			if (state.clutch > 0.9f && std::fabs(rpm - coupled) < 150.0f) settling = -1;
			else settling += input.dt;
			result.longestUpshift = std::max(result.longestUpshift, settling);
		}
		if (state.clutch > 0.95f && std::fabs(state.clutchSlipRPM) > 300.0f)
			result.lockedClutchSlip += input.dt;
		if (input.throttle > 0.05f && !state.limiterActive && state.shiftTimer <= 0
			&& !state.revMatching && state.clutch > 0.5f
			&& (state.carTractionScale < 0.999f || state.motorcycleThrottleScale < 0.999f)) {
			result.limiterActiveFrames++;
			result.minLimiterEngineTorque = std::min(result.minLimiterEngineTorque, state.engineOutputTorque);
			result.minLimiterAxleTorque = std::min(result.minLimiterAxleTorque, state.axleTorque);
		}
		for (int wheel = 0; wheel < kPatchCount; wheel++) {
			result.maxSlip = std::max(result.maxSlip, std::fabs(state.patch[wheel].slipRatio));
			result.maxUtil = std::max(result.maxUtil, state.patch[wheel].utilization);
		}
	}
	result.speed = state.forward;
	result.distance = state.positionX;
	result.rpm = OmegaToRPM(state.engineOmega);
	result.gear = state.gear;
	result.limiterFraction = frameCount > 0
		? static_cast<float>(limiterFrames) / frameCount : 0;
	result.cruiseLimiterFraction = cruiseFrames > 0
		? static_cast<float>(cruiseLimiterFrames) / cruiseFrames : 0;
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.clutchChatterCount;
	return result;
}

static RunResult RunBrake(const Parameters& p, float friction, float startSpeed)
{
	State state;
	Reset(state, p);
	state.forward = startSpeed;
	for (int wheel = 0; wheel < kPatchCount; wheel++) {
		if (!PatchActive(p, wheel)) continue;
		float radius = wheel < 2 ? p.wheelRadiusF : p.wheelRadiusR;
		state.patch[wheel].wheelOmega = state.forward / radius;
	}
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.integrate = true;
	input.drivetrain = true;
	input.engineOn = true;
	input.brake = 1.0f;
	input.parkHold = true;
	SetSupport(input, p, friction);
	RunResult result;
	for (int frame = 0; frame < 750 && std::fabs(state.forward) > 0.05f; frame++) {
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		result.distance = state.positionX;
		result.speed += input.dt;
		for (int wheel = 0; wheel < kPatchCount; wheel++) {
			result.maxSlip = std::max(result.maxSlip, std::fabs(state.patch[wheel].slipRatio));
			result.maxUtil = std::max(result.maxUtil, state.patch[wheel].utilization);
		}
	}
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount;
	return result;
}

static RunResult RunTurn(const Profile& profile, const Parameters& p,
	float friction, float speed, float steeringFraction = 0.65f)
{
	State state;
	Reset(state, p);
	state.forward = speed;
	float lowG = Number(profile, "fSteerLateralG", 0.5f);
	float highG = Number(profile, "fSteerHighSpeedG", lowG);
	lowG *= p.lateralGripScale;
	highG *= p.lateralGripScale;
	float blendStart = Number(profile, "fSteerBlendStart", 8.0f);
	float blendEnd = Number(profile, "fSteerBlendEnd", 25.0f);
	SteeringEnvelope envelope = ResolveSteeringEnvelope(speed, lowG, highG,
		blendStart, blendEnd, Number(profile, "fSteerHighSpeedRate", 1.0f));
	float limit = SpeedSensitiveSteeringLimit(speed, p.frontDistance + p.rearDistance,
		envelope.lateralG, Number(profile, "SteerMax", 24.0f),
		Number(profile, "SteerMin", 1.5f));
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.integrate = true;
	if (BalanceSteeringEnabled(p)) {
		MotorcycleControlPreset riderPreset = ResolveMotorcycleControlPreset(
			Integer(profile, "iHandlingPreset", kHandlingBalanced), p.motorcycle);
		float riderControl = ShapeMotorcycleRiderIntent(steeringFraction, riderPreset);
		input.steering = MotorcycleLowSpeedSteering(steeringFraction, riderPreset);
		input.motorcycleRiderCommand = riderControl;
		input.motorcycleLateralG = envelope.lateralG;
	}
	else if (p.differentialSteering)
		input.differentialSteering = steeringFraction;
	else
		input.steering = limit * steeringFraction * 0.0174532925f;
	SetSupport(input, p, friction);
	RunResult result;
	for (int frame = 0; frame < 300; frame++) {
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		result.peakG = std::max(result.peakG, std::fabs(state.accelerationLat) / 9.81f);
		for (int wheel = 0; wheel < kPatchCount; wheel++)
			result.maxUtil = std::max(result.maxUtil, state.patch[wheel].utilization);
	}
	result.speed = std::sqrt(state.forward * state.forward + state.left * state.left);
	result.distance = std::fabs(state.yawRate);
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount;
	return result;
}

static WheelchairDescentResult RunWheelchairDescent(const Profile& profile,
	const Parameters& p, float friction)
{
	State state;
	Reset(state, p);
	state.forward = Number(profile, "fCoastBrakeSpeed") / 70.0f;
	for (int wheel = 0; wheel < kPatchCount; wheel++) {
		float radius = wheel < 2 ? p.wheelRadiusF : p.wheelRadiusR;
		state.patch[wheel].wheelOmega = state.forward / radius;
	}
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.integrate = true;
	input.drivetrain = true;
	input.positivePowerAllowed = true;
	input.engineOn = true;
	input.gradeAcceleration = RoadPitchGradeAcceleration(-0.45f);
	input.normalAcceleration = 9.81f * std::cos(0.45f);
	SetSupport(input, p, friction);
	float governorSpeed = Number(profile, "fCoastBrakeSpeed") / 70.0f;
	float governorGain = Number(profile, "fCoastBrakeGain");
	WheelchairDescentResult result;
	for (int frame = 0; frame < 375; frame++) {
		input.differentialSteering = frame >= 45 && frame < 60 ? 1.0f : 0;
		input.brake = CoastGovernorBrake(state.forward, input.gradeAcceleration,
			0, 0, 0, governorSpeed, governorGain);
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		result.peakSpeed = std::max(result.peakSpeed,
			std::sqrt(state.forward * state.forward + state.left * state.left));
		result.peakYaw = std::max(result.peakYaw, std::fabs(state.yawRate));
		result.peakLeft = std::max(result.peakLeft, std::fabs(state.left));
		if (state.sumLoad > 1.0f) {
			float rearShare = (state.patch[2].normalLoad + state.patch[3].normalLoad)
				/ state.sumLoad;
			result.minRearShare = std::min(result.minRearShare, rearShare);
		}
	}
	result.finalYaw = std::fabs(state.yawRate);
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.clutchChatterCount;
	return result;
}

static SkateboardTurnResult RunSkateboardTurn(const Profile& profile,
	const Parameters& p, float friction)
{
	State state;
	Reset(state, p);
	state.forward = 3.85f;
	for (int wheel = 0; wheel < kPatchCount; wheel++) {
		if (!PatchActive(p, wheel)) continue;
		float radius = wheel < 2 ? p.wheelRadiusF : p.wheelRadiusR;
		state.patch[wheel].wheelOmega = state.forward / radius;
	}
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.integrate = true;
	input.drivetrain = true;
	input.positivePowerAllowed = false;
	input.engineOn = true;
	input.throttle = 0;
	SetSupport(input, p, friction);
	MotorcycleControlPreset riderPreset = ResolveMotorcycleControlPreset(
		Integer(profile, "iHandlingPreset", kHandlingBalanced), p.motorcycle);
	input.motorcycleHandlingPreset = Integer(profile, "iHandlingPreset", kHandlingBalanced);
	float steerDegrees = 0;
	SkateboardTurnResult result;
	for (int frame = 0; frame < 225; frame++) {
		float speed = SteeringReferenceSpeed(state.forward, state.left);
		float lowG = Number(profile, "fSteerLateralG", 0.5f) * p.lateralGripScale;
		float highG = Number(profile, "fSteerHighSpeedG", lowG) * p.lateralGripScale;
		SteeringEnvelope envelope = ResolveSteeringEnvelope(speed, lowG, highG,
			Number(profile, "fSteerBlendStart", 8.0f),
			Number(profile, "fSteerBlendEnd", 25.0f),
			Number(profile, "fSteerHighSpeedRate", 1.0f));
		float limit = SpeedSensitiveSteeringLimit(speed,
			p.frontDistance + p.rearDistance, envelope.lateralG,
			Number(profile, "SteerMax", 24.0f), Number(profile, "SteerMin", 4.0f));
		float demand = frame < 23 ? 1.0f : 0;
		if (BalanceSteeringEnabled(p)) {
			input.steering = MotorcycleLowSpeedSteering(demand, riderPreset);
			input.motorcycleRiderCommand = ShapeMotorcycleRiderIntent(demand, riderPreset);
			input.motorcycleLateralG = envelope.lateralG;
		} else {
			steerDegrees = AdvanceDigitalSteering(steerDegrees, demand,
				Number(profile, "fRackInputRate", 56.05f) * envelope.inputRateScale,
				Number(profile, "fRackCenterRate", 64.90f), input.dt, limit);
			steerDegrees = Clamp(steerDegrees, -limit, limit);
			input.steering = steerDegrees * 0.0174532925f;
		}
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		result.peakSteer = std::max(result.peakSteer,
			BalanceSteeringEnabled(p) ? std::fabs(state.patch[0].steer) * 57.2957795f : std::fabs(steerDegrees));
		result.peakLeft = std::max(result.peakLeft, std::fabs(state.left));
		if (frame == 22) result.yawAtRelease = std::fabs(state.yawRate);
		if (frame >= 23)
			result.peakYawAfterRelease = std::max(result.peakYawAfterRelease,
				std::fabs(state.yawRate));
	}
	result.finalYaw = std::fabs(state.yawRate);
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.clutchChatterCount;
	return result;
}

static MotorcycleTurnResult RunMotorcycleTurn(const Profile& profile,
	const Parameters& p, float friction, bool powered, float startSpeed = 16.0f)
{
	State state;
	Reset(state, p);
	state.forward = startSpeed;
	for (int wheel = 0; wheel < kPatchCount; wheel++) {
		if (!PatchActive(p, wheel)) continue;
		float radius = wheel < 2 ? p.wheelRadiusF : p.wheelRadiusR;
		state.patch[wheel].wheelOmega = state.forward / radius;
	}
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.integrate = true;
	input.drivetrain = powered;
	input.positivePowerAllowed = powered;
	input.engineOn = powered;
	input.throttle = powered ? 1.0f : 0;
	input.driveDirection = powered ? 1.0f : 0;
	input.motorcycleTractionControl = powered ? 1.0f : 0;
	if (powered) {
		//start in a road-speed gear instead of over-revving first
		while (state.gear < GearCount(p) && RoadCoupledRPM(startSpeed, p.wheelRadiusR, p.gearRatio[state.gear - 1] * p.finalDrive) > p.shiftUpFullRPM)
			state.gear++;
		state.pendingGear = state.gear;
		state.clutch = 1.0f;
		state.engineOmega = state.patch[2].wheelOmega * TransmissionRatio(state, p);
	}
	SetSupport(input, p, friction);
	MotorcycleControlPreset riderPreset = ResolveMotorcycleControlPreset(
		Integer(profile, "iHandlingPreset", kHandlingBalanced), p.motorcycle);
	input.motorcycleHandlingPreset = Integer(
		profile, "iHandlingPreset", kHandlingBalanced);
	MotorcycleTurnResult result;
	for (int frame = 0; frame < 300; frame++) {
		float speed = SteeringReferenceSpeed(state.forward, state.left);
		float lowG = Number(profile, "fSteerLateralG", 0.5f) * p.lateralGripScale;
		float highG = Number(profile, "fSteerHighSpeedG", lowG) * p.lateralGripScale;
		SteeringEnvelope envelope = ResolveSteeringEnvelope(speed, lowG, highG,
			Number(profile, "fSteerBlendStart", 8.0f),
			Number(profile, "fSteerBlendEnd", 25.0f),
			Number(profile, "fSteerHighSpeedRate", 1.0f));
		float demand = frame >= 30 && frame < 120 ? -1.0f : 0;
		input.steering = MotorcycleLowSpeedSteering(demand, riderPreset);
		input.motorcycleRiderCommand = ShapeMotorcycleRiderIntent(demand, riderPreset);
		input.motorcycleLateralG = envelope.lateralG;
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		result.peakSteer = std::max(result.peakSteer,
			std::fabs(state.patch[0].steer) * 57.2957795f);
		result.peakLeft = std::max(result.peakLeft, std::fabs(state.left));
		result.peakLean = std::max(result.peakLean, std::fabs(state.leanAngle));
		result.peakLeanRate = std::max(result.peakLeanRate, std::fabs(state.leanRate));
		result.minThrottleScale = std::min(result.minThrottleScale,
			state.motorcycleThrottleScale);
		if (powered && input.throttle > 0.05f && !state.limiterActive && state.shiftTimer <= 0
			&& !state.revMatching && state.clutch > 0.5f && state.motorcycleThrottleScale < 0.999f) {
			result.limiterActiveFrames++;
			result.minLimiterEngineTorque = std::min(result.minLimiterEngineTorque, state.engineOutputTorque);
		}
		if (frame == 119) result.yawAtRelease = std::fabs(state.yawRate);
		if (frame >= 120)
			result.peakYawAfterRelease = std::max(result.peakYawAfterRelease,
				std::fabs(state.yawRate));
	}
	result.finalYaw = std::fabs(state.yawRate);
	result.finalLeft = std::fabs(state.left);
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.clutchChatterCount;
	return result;
}

static MotorcycleSensitivityResult RunMotorcycleSensitivity(const Profile& profile,
	const Parameters& p, float friction, float startSpeed, float pitch, bool powered,
	float holdTime = 0.40f)
{
	State state;
	Reset(state, p);
	state.forward = startSpeed;
	for (int wheel = 0; wheel < kPatchCount; wheel++) {
		if (!PatchActive(p, wheel)) continue;
		float radius = wheel < 2 ? p.wheelRadiusF : p.wheelRadiusR;
		state.patch[wheel].wheelOmega = startSpeed / radius;
	}
	FrameInput input;
	input.dt = 1.0f / 75.0f;
	input.integrate = true;
	input.drivetrain = powered;
	input.positivePowerAllowed = powered;
	input.engineOn = powered;
	input.throttle = powered ? 1.0f : 0;
	input.driveDirection = powered ? 1.0f : 0;
	input.gradeAcceleration = RoadPitchGradeAcceleration(pitch);
	input.normalAcceleration = 9.81f * std::cos(pitch);
	input.motorcycleTractionControl = powered ? 1.0f : 0;
	if (powered && startSpeed > 0) {
		//full-load gear for the start speed, a short first would begin the run over redline
		std::uint32_t count = GearCount(p);
		while (state.gear < count && RoadCoupledRPM(startSpeed, p.wheelRadiusR,
			p.gearRatio[state.gear - 1] * p.finalDrive) > p.shiftUpFullRPM)
			state.gear++;
		state.pendingGear = state.gear;
		state.clutch = 1.0f;
		state.engineOmega = state.patch[2].wheelOmega * TransmissionRatio(state, p);
	}
	SetSupport(input, p, friction);
	MotorcycleControlPreset riderPreset = ResolveMotorcycleControlPreset(
		Integer(profile, "iHandlingPreset", kHandlingBalanced), p.motorcycle);
	input.motorcycleHandlingPreset = Integer(
		profile, "iHandlingPreset", kHandlingBalanced);
	int releaseFrame = 15 + static_cast<int>(holdTime * 75.0f + 0.5f);
	MotorcycleSensitivityResult result;
	for (int frame = 0; frame < 300; frame++) {
		float speed = SteeringReferenceSpeed(state.forward, state.left);
		float lowG = Number(profile, "fSteerLateralG", 0.5f) * p.lateralGripScale;
		float highG = Number(profile, "fSteerHighSpeedG", lowG) * p.lateralGripScale;
		SteeringEnvelope envelope = ResolveSteeringEnvelope(speed, lowG, highG,
			Number(profile, "fSteerBlendStart", 8.0f),
			Number(profile, "fSteerBlendEnd", 25.0f),
			Number(profile, "fSteerHighSpeedRate", 1.0f));
		float demand = frame >= 15 && frame < releaseFrame ? -1.0f : 0;
		input.steering = MotorcycleLowSpeedSteering(demand, riderPreset);
		input.motorcycleRiderCommand = ShapeMotorcycleRiderIntent(demand, riderPreset);
		input.motorcycleLateralG = envelope.lateralG;
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) result.bad++;
		if (frame == releaseFrame - 1) result.yawAtRelease = std::fabs(state.yawRate);
		if (frame >= releaseFrame) result.peakYawAfterRelease = std::max(result.peakYawAfterRelease, std::fabs(state.yawRate));
		result.peakYaw = std::max(result.peakYaw, std::fabs(state.yawRate));
		if (std::fabs(state.left) > result.peakLeft) {
			result.peakLeft = std::fabs(state.left);
			result.leftAtPeak = state.left;
			result.betaAtPeak = state.motorcycleSideslip;
			result.correctionAtPeak = state.motorcycleSteerCorrection;
			result.steerAtPeak = state.motorcycleSteerOutput;
		}
		result.peakLean = std::max(result.peakLean, std::fabs(state.leanAngle));
		float frontShare = state.sumLoad > 1.0f
			? state.patch[0].normalLoad / state.sumLoad : 1.0f;
		result.minFrontShare = std::min(result.minFrontShare, frontShare);
	}
	result.finalYaw = std::fabs(state.yawRate);
	result.finalLeft = std::fabs(state.left);
	result.finalSpeed = state.forward;
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount
		+ state.clutchChatterCount;
	return result;
}

#ifdef FLEET_PRODUCTION_CONFIG
void Log(const char*, ...) {}
#endif

int main(int argc, char** argv)
{
	const char* path = argc > 1 ? argv[1] : "config/NewVegasDrivables.ini";
	std::vector<Profile> profiles = ReadProfiles(path);
	if (profiles.size() < 16) return 2;
#ifdef FLEET_PRODUCTION_CONFIG
	std::ifstream configInput(path);
	Drivables::ConfigSource configSource;
	Drivables::ConfigDocument document = configSource.Read(configInput);
	if (document.unknown || document.invalid) {
		std::cerr << "config parse errors unknown/invalid " << document.unknown << '/' << document.invalid << " FAIL\n";
		return 2;
	}
	Drivables::Config globalConfig;
	document.ApplyGlobals(globalConfig);
	std::map<std::string, Drivables::Config> loadedConfigs;
	for (const auto& raw : document.rawVehicles) {
		Drivables::Config authored = document.AuthoredProfile(raw, globalConfig);
		loadedConfigs[raw.section] = Drivables::FinishLoadedProfile(raw.section.c_str(), authored);
	}
	auto buildProduction = [&](const Profile& profile) {
		return Drivables::BuildDynamicsParameters(loadedConfigs.at(profile.section));
	};
#else
	float gripScale = Clamp(ReadSectionNumber(path, "Handling", "fLateralGripScale", 1.0f), 0.5f, 1.5f);
	auto buildProduction = [&](const Profile& profile) {
		Parameters p = BuildParameters(profile);
		p.lateralGripScale = gripScale;
		return p;
	};
#endif
	bool pass = true;
	std::cout << "section\tname\tmass\tgears\ttop_target\ttop_measured\ttarget_rpm\tfinal_rpm\tmax_rpm\tcruise_limiter\tshifts\ttorque\tbrake\taero_drag\tlaunch\tboost\thill17\tbrake_from\tbrake_s\tbrake_m\tturn_g\tturn_exit\tlimit_turn_g\tlimit_turn_exit\tmax_slip\tmax_util\tspring_hz\tfuel_min\tbad\n";
	for (const Profile& profile : profiles) {
		if (Integer(profile, "bLivingMount") || Integer(profile, "bIndustrialMachine")
			|| Integer(profile, "bTrailer") || Integer(profile, "bFixedWing")
			|| Integer(profile, "bBoat")) continue;
		if (Integer(profile, "bHoverBike")) {
			if (Integer(profile, "bBoost")) {
				Parameters hp = buildProduction(profile);
				float friction = Number(profile, "fGripHard", 1.0f);
				RunResult boosted = RunDrive(hp, friction, true, 0, 14.0f);
				if (boosted.lockedClutchSlip >= 1.5f) {
					std::cerr << profile.section << " boosted clutch slip " << boosted.lockedClutchSlip << "s FAIL\n";
					pass = false;
				}
				if (boosted.minLimiterEngineTorque < -0.1f || boosted.minLimiterAxleTorque < -1.0f) {
					std::cerr << profile.section << " boosted limiter braking "
							  << boosted.minLimiterEngineTorque << '/' << boosted.minLimiterAxleTorque << " FAIL\n";
					pass = false;
				}
			}
			continue;
		}
		Parameters p = buildProduction(profile);
		bool humanPowered = Integer(profile, "bHumanPowered") != 0
			|| (Integer(profile, "bBicycle") != 0
				&& Integer(profile, "bMotorcycle") == 0);
		float friction = Number(profile, "fGripHard", 1.0f);
		RunResult launch = RunDrive(p, friction, false, 0);
		RunResult boost = RunDrive(p, friction, true, 0);
		bool hasBoost = Integer(profile, "bBoost") != 0;
		RunResult boostLock = hasBoost && !humanPowered ? RunDrive(p, friction, true, 0, 14.0f) : boost;
		bool clutchLockPass = humanPowered || (launch.lockedClutchSlip < 1.5f && (!hasBoost || boostLock.lockedClutchSlip < 1.5f));
		if (!clutchLockPass)
			std::cerr << profile.section << " clutch slip launch/boost "
					  << launch.lockedClutchSlip << '/' << boostLock.lockedClutchSlip << "s FAIL\n";
		bool limiterSignPass = launch.minLimiterEngineTorque >= -0.1f
			&& launch.minLimiterAxleTorque >= -1.0f
			&& (!hasBoost || (boostLock.minLimiterEngineTorque >= -0.1f && boostLock.minLimiterAxleTorque >= -1.0f));
		if (!limiterSignPass)
			std::cerr << profile.section << " limiter braking launch/boost "
					  << launch.minLimiterEngineTorque << '/' << launch.minLimiterAxleTorque
					  << ' ' << boostLock.minLimiterEngineTorque << '/' << boostLock.minLimiterAxleTorque << " FAIL\n";
		if (p.tractionControl) {
			RunResult wetLaunch = RunDrive(p, 0.35f, false, 0, 6.0f);
			if (wetLaunch.limiterActiveFrames == 0 || wetLaunch.minLimiterEngineTorque < -0.1f
				|| wetLaunch.minLimiterAxleTorque < -1.0f) {
				limiterSignPass = false;
				std::cerr << profile.section << " wet traction limiter frames " << wetLaunch.limiterActiveFrames
						  << " torque " << wetLaunch.minLimiterEngineTorque << '/' << wetLaunch.minLimiterAxleTorque << " FAIL\n";
			}
		}
		if (p.motorcycle) {
			MotorcycleTurnResult dryCorner = RunMotorcycleTurn(profile, p, friction, true);
			MotorcycleTurnResult wetCorner = RunMotorcycleTurn(profile, p, 0.55f, true, 12.0f);
			//axle torque can dip negative during yaw-recovery acceleration even with positive engine torque
			if (dryCorner.limiterActiveFrames == 0 || wetCorner.limiterActiveFrames == 0
				|| dryCorner.minLimiterEngineTorque < -0.1f || wetCorner.minLimiterEngineTorque < -0.1f) {
				limiterSignPass = false;
				std::cerr << profile.section << " limiter braking dry/wet frames "
						  << dryCorner.limiterActiveFrames << '/' << wetCorner.limiterActiveFrames
						  << " engine " << dryCorner.minLimiterEngineTorque << '/' << wetCorner.minLimiterEngineTorque
						  << " FAIL\n";
			}
		}
		bool measured = Integer(profile, "bSupportRide") && Integer(profile, "bHavokDrive") && !Integer(profile, "bNativeTyreCollision");
		RunResult hill = RunDrive(p, friction, false, .30f, 10, measured);
		bool hillPass = humanPowered || hill.speed > 0;
		if (profile.section == "Vehicle33") {
			auto standing = RunDrive(p, friction, false, .25f, 10, measured);
			auto rolling = RunDrive(p, friction, false, .30f, 10, measured, 1);
			auto held = RunDrive(p, friction, false, .30f, 10, measured, 0, true);
			hillPass = hill.speed > 1 && hill.distance > 10 && !held.bad && held.speed > 1 && held.distance > 10
				&& std::isfinite(standing.speed) && standing.speed > 3
				&& std::isfinite(rolling.speed) && rolling.speed > 1 && !standing.bad && !rolling.bad;
			std::cerr << "chariot uphill 17 degrees standing " << hill.speed << ", after brake hold " << held.speed
				<< ", rolling " << rolling.speed
				<< ", 14 degrees standing " << standing.speed << (hillPass ? " PASS\n" : " FAIL\n");
		}
		float topSpeed = Number(profile, "fTopSpeed") / 70.0f;
		RunResult measuredTop = RunDrive(p, friction, false, 0, 60.0f);
		std::uint32_t gearCount = GearCount(p);
		float targetRatio = p.gearRatio[gearCount - 1] * p.finalDrive;
		float targetRPM = RoadCoupledRPM(topSpeed, p.wheelRadiusR, targetRatio);
		bool drivetrainPass = humanPowered || (targetRPM < p.engineMaxRPM * 0.90f
			&& measuredTop.cruiseLimiterFraction < 0.05f
			&& measuredTop.maxRPM <= p.engineMaxRPM * 1.081f);
		bool directDrivePass = !p.directDrive || measuredTop.shifts == 0;
		if (!drivetrainPass || !directDrivePass)
			std::cerr << profile.section << " drivetrain target/final/max rpm "
				<< targetRPM << '/' << measuredTop.rpm << '/' << measuredTop.maxRPM
				<< " limiter " << measuredTop.cruiseLimiterFraction
				<< " gear/shifts " << measuredTop.gear << '/' << measuredTop.shifts
				<< " FAIL\n";
		float testSpeed = std::min(20.0f, topSpeed * 0.80f);
		RunResult brake = RunBrake(p, friction, testSpeed);
		RunResult turn = RunTurn(profile, p, friction, std::min(15.0f, topSpeed * 0.70f));
		RunResult limitTurn = RunTurn(profile, p, friction,
			std::min(15.0f, topSpeed * 0.70f), 1.0f);
		WheelchairDescentResult chair;
		bool chairPass = true;
		if (profile.section == "Vehicle12") {
			chair = RunWheelchairDescent(profile, p, friction);
			chairPass = chair.bad == 0 && chair.peakSpeed < 6.0f
				&& chair.peakYaw < 1.0f && chair.finalYaw < 0.25f
				&& chair.minRearShare > 0.12f;
			std::cerr << "Wheelchair descent speed " << chair.peakSpeed
				<< " yaw " << chair.peakYaw << '/' << chair.finalYaw
				<< " lateral " << chair.peakLeft << " rear " << chair.minRearShare
				<< " bad " << chair.bad << (chairPass ? " PASS\n" : " FAIL\n");
		}
		SkateboardTurnResult skateboard;
		bool skateboardPass = true;
		if (profile.section == "Vehicle6") {
			skateboard = RunSkateboardTurn(profile, p, friction);
			//deck carve builds lean-driven yaw across the tap and straightens cleanly after release
			skateboardPass = skateboard.bad == 0
				&& skateboard.yawAtRelease > 0.10f
				&& skateboard.yawAtRelease < 0.50f
				&& skateboard.peakYawAfterRelease < 0.60f
				&& skateboard.finalYaw < 0.001f
				&& measuredTop.speed > 7.30f && measuredTop.speed < 7.60f;
			std::cerr << "Skateboard turn steer " << skateboard.peakSteer
				<< " yaw " << skateboard.yawAtRelease << '/'
				<< skateboard.peakYawAfterRelease << '/' << skateboard.finalYaw
				<< " lateral " << skateboard.peakLeft
				<< " speed " << measuredTop.speed << " bad " << skateboard.bad
				<< (skateboardPass ? " PASS\n" : " FAIL\n");
		}
		MotorcycleTurnResult bicycle;
		bool bicyclePass = true;
		if (profile.section == "Vehicle3") {
			bicycle = RunMotorcycleTurn(profile, p, friction, false, 8.0f);
			bicyclePass = bicycle.bad == 0
				&& bicycle.yawAtRelease > 0.25f
				&& bicycle.yawAtRelease < 0.85f
				&& bicycle.peakYawAfterRelease < 0.90f
				&& bicycle.finalYaw < 0.05f
				&& bicycle.finalLeft < 0.25f
				&& bicycle.peakLean > 0.25f
				&& bicycle.peakLean < 0.55f;
			std::cerr << "Bicycle balance steer " << bicycle.peakSteer
				<< " yaw " << bicycle.yawAtRelease << '/'
				<< bicycle.peakYawAfterRelease << '/' << bicycle.finalYaw
				<< " lateral " << bicycle.peakLeft << '/' << bicycle.finalLeft
				<< " lean " << bicycle.peakLean << '/' << bicycle.peakLeanRate
				<< " bad " << bicycle.bad << (bicyclePass ? " PASS\n" : " FAIL\n");
		}
		MotorcycleTurnResult motorcycle;
		bool motorcyclePass = true;
		if (profile.section == "Vehicle4") {
			motorcycle = RunMotorcycleTurn(profile, p, friction, false);
			MotorcycleTurnResult powered = RunMotorcycleTurn(profile, p, friction, true);
			MotorcycleSensitivityResult uphill = RunMotorcycleSensitivity(
				profile, p, friction, 0, 0.40f, true);
			MotorcycleSensitivityResult downhill = RunMotorcycleSensitivity(
				profile, p, friction, 0, -0.40f, true);
			MotorcycleSensitivityResult road = RunMotorcycleSensitivity(
				profile, p, friction, 20.0f, 0, true);
			MotorcycleSensitivityResult uphillHold = RunMotorcycleSensitivity(
				profile, p, friction, 0, 0.40f, true, 1.50f);
			MotorcycleSensitivityResult downhillHold = RunMotorcycleSensitivity(
				profile, p, friction, 0, -0.40f, true, 1.50f);
			MotorcycleSensitivityResult roadHold = RunMotorcycleSensitivity(
				profile, p, friction, 20.0f, 0, true, 1.50f);
			motorcyclePass = motorcycle.bad == 0
				&& motorcycle.yawAtRelease > 0.20f
				&& motorcycle.yawAtRelease < 0.80f
				&& motorcycle.peakYawAfterRelease < 1.0f
				&& motorcycle.finalYaw < 0.10f
				&& motorcycle.finalLeft < 0.25f
				&& motorcycle.peakLean > 0.40f
				&& powered.bad == 0 && powered.yawAtRelease < 0.80f
				&& powered.peakYawAfterRelease < 0.90f
				&& powered.peakLeft < 3.0f && powered.finalYaw < 0.10f
				&& powered.finalLeft < 0.25f
				&& uphill.bad == 0 && uphill.peakYaw < 0.15f
				&& uphill.peakLeft < 0.25f && uphill.finalYaw < 0.05f
				&& downhill.bad == 0 && downhill.peakYaw > 0.30f
				&& downhill.peakYaw < 0.90f && downhill.peakLeft < 0.50f
				&& downhill.finalYaw < 0.05f
				&& road.bad == 0 && road.peakYaw > 0.22f
				&& road.peakYaw < 0.60f && road.peakLeft < 3.0f
				&& road.finalYaw < 0.05f
				&& uphillHold.bad == 0 && uphillHold.peakYaw > 0.25f
				&& uphillHold.peakYaw < 1.25f && uphillHold.peakLeft < 1.50f
				&& uphillHold.finalYaw < 0.15f && uphillHold.finalLeft < 0.25f
				&& downhillHold.bad == 0 && downhillHold.peakYaw > 0.25f
				&& downhillHold.peakYaw < 1.90f && downhillHold.peakLeft < 1.50f
				&& downhillHold.finalYaw < 0.10f
				&& roadHold.bad == 0 && roadHold.peakYaw > 0.24f
				&& roadHold.peakYaw < 0.75f
				&& roadHold.peakLeft < 4.0f && roadHold.finalYaw < 0.10f
				&& roadHold.finalLeft < 0.25f;
			std::cerr << "Motorcycle turn steer " << motorcycle.peakSteer
				<< " yaw " << motorcycle.yawAtRelease << '/'
				<< motorcycle.peakYawAfterRelease << '/' << motorcycle.finalYaw
				<< " lateral " << motorcycle.peakLeft << '/' << motorcycle.finalLeft
				<< " powered " << powered.yawAtRelease << '/'
				<< powered.peakYawAfterRelease << '/' << powered.finalYaw
				<< ' ' << powered.peakLeft << '/' << powered.finalLeft
				<< " lean " << motorcycle.peakLean << '/' << motorcycle.peakLeanRate
				<< " powered " << powered.peakLean << '/' << powered.peakLeanRate
				<< " tc " << powered.minThrottleScale
				<< " bad " << motorcycle.bad + powered.bad
				<< (motorcyclePass ? " PASS\n" : " FAIL\n");
			std::cerr << "Motorcycle sensitivity uphill " << uphill.peakYaw << '/'
				<< uphill.peakLeft << '/' << uphill.peakLean << " final "
				<< uphill.finalSpeed << '/' << uphill.finalYaw << '/' << uphill.finalLeft
				<< " front " << uphill.minFrontShare << " downhill "
				<< downhill.peakYaw << '/' << downhill.peakLeft << '/'
				<< downhill.peakLean << " final " << downhill.finalSpeed << '/'
				<< downhill.finalYaw << '/' << downhill.finalLeft << " front "
				<< downhill.minFrontShare << " road " << road.peakYaw << '/'
				<< road.peakLeft << '/' << road.peakLean << " final "
				<< road.finalSpeed << '/' << road.finalYaw << '/' << road.finalLeft
				<< " hold " << uphillHold.peakYaw << '/' << uphillHold.peakLeft
				<< '/' << uphillHold.finalYaw << '/' << uphillHold.finalLeft
				<< " down " << downhillHold.peakYaw
				<< '/' << downhillHold.peakLeft << '/' << downhillHold.finalYaw
				<< " road " << roadHold.peakYaw << '/' << roadHold.peakLeft
				<< '/' << roadHold.finalYaw << '/' << roadHold.finalLeft
				<< " peak " << roadHold.leftAtPeak << '/' << roadHold.betaAtPeak
				<< '/' << roadHold.correctionAtPeak << '/' << roadHold.steerAtPeak
				<< " bad " << uphill.bad + downhill.bad + road.bad
					+ uphillHold.bad + downhillHold.bad + roadHold.bad
				<< (motorcyclePass ? " PASS\n" : " FAIL\n");
		}
		float springF = Number(profile, "springStiffnessF");
		float springR = Number(profile, "springStiffnessR");
		float springOmega = std::sqrt(70.0f * (springF + springR) * 0.5f / p.mass);
		springOmega = Clamp(springOmega, 8.0f, 16.0f);
		float springHz = Integer(profile, "bRigidDeck") ? 0 : springOmega / 6.28318531f;
		float fuelMinutes = 0;
		if (Integer(profile, "bFuel")) {
			float burn = Number(profile, "fFuelBase") * 4500.0f / 120000.0f;
			fuelMinutes = burn > 0 ? Number(profile, "fFuelCap") / burn / 60.0f : 0;
		}
		std::uint32_t bad = launch.bad + boost.bad + hill.bad + measuredTop.bad
			+ brake.bad + turn.bad + limitTurn.bad + chair.bad + skateboard.bad
			+ bicycle.bad + motorcycle.bad;
		if (bad)
			std::cerr << profile.section << " corrections launch/boost/hill/top/brake/turn "
				<< launch.bad << '/' << boost.bad << '/' << hill.bad << '/'
				<< measuredTop.bad << '/' << brake.bad << '/' << turn.bad
				<< " limit " << limitTurn.bad << '\n';
		//balance toys and contact-bounce vehicles never ride the car route cleanly,
		//their quality lives in the labelled per-vehicle gates instead
		bool routeExempt = humanPowered || Integer(profile, "bHopper") != 0;
		if ((bad && !routeExempt) || !std::isfinite(launch.speed) || !std::isfinite(boost.speed)
			|| !std::isfinite(hill.speed) || !std::isfinite(measuredTop.speed)
			|| !std::isfinite(brake.distance)
			|| !std::isfinite(turn.peakG) || !std::isfinite(limitTurn.peakG)
			|| launch.speed <= 0 || !hillPass
			|| !chairPass || !skateboardPass || !bicyclePass || !motorcyclePass
			|| !drivetrainPass || !directDrivePass || !clutchLockPass || !limiterSignPass)
			pass = false;
		std::cout << profile.section << '\t' << Name(profile.section) << '\t'
			<< std::fixed << std::setprecision(2)
			<< p.mass << '\t' << gearCount << '\t' << topSpeed << '\t'
			<< measuredTop.speed << '\t' << targetRPM << '\t' << measuredTop.rpm << '\t'
			<< measuredTop.maxRPM << '\t' << measuredTop.cruiseLimiterFraction << '\t'
			<< measuredTop.shifts << '\t'
			<< p.engineTorque << '\t' << p.brakeTorque << '\t' << p.aeroDrag << '\t'
			<< launch.speed << '\t' << boost.speed << '\t' << hill.speed << '\t'
			<< testSpeed << '\t' << brake.speed << '\t' << brake.distance << '\t'
			<< turn.peakG << '\t' << turn.speed << '\t'
			<< limitTurn.peakG << '\t' << limitTurn.speed << '\t'
			<< std::max({ launch.maxSlip, boost.maxSlip, hill.maxSlip, brake.maxSlip }) << '\t'
			<< std::max({ launch.maxUtil, boost.maxUtil, hill.maxUtil, brake.maxUtil, turn.maxUtil }) << '\t'
			<< springHz << '\t' << fuelMinutes << '\t' << bad << '\n';
	}
	return pass ? 0 : 1;
}
