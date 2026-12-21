#define main FleetCalibrationMain
#include "FleetCalibration.cpp"
#undef main
#include <cassert>
#include <limits>
#include "BalancedMotorcycle.h"
#include "../drivables/ConfigDocument.h"
#include "../drivables/ProfileConfig.h"
#include "../dynamics/PatchDynamicsStep.h"
#include "../dynamics/RiderFitnessPolicy.h"

namespace Drivables::RiderFitness {
	::RiderFitness::Profile ReadProfile(const Config& config);
	void ScaleDynamics(Parameters& parameters, const ::RiderFitness::Factors& factors);
}

static float PartThrottleDistance(const Parameters& p, float grip, float pedal, bool measured,
	float slope = 0, bool wet = false)
{
	State state;
	Reset(state, p);
	float grade = slope * 0.0174532925f;
	float gravity = -9.81f * std::sin(grade);
	FrameInput input;
	input.dt = 1.0f / 75;
	input.integrate = input.drivetrain = input.engineOn = input.positivePowerAllowed = true;
	input.throttle = pedal;
	input.driveDirection = 1;
	input.normalAcceleration = 9.81f * std::cos(grade);
	input.tractionAid = wet ? 1.0f : 0;
	input.tractionAidSlipQ = 1;
	input.motorcycleTractionControl = p.motorcycle ? 1.0f : 0;
	SetSupport(input, p, grip * (1 - 0.30f * input.tractionAid));
	input.suspensionLoadMeasured = input.suspensionLoadAuthority = measured;
	for (float& load : input.suspensionLoad) load = p.mass * input.normalAcceleration * 0.25f;
	float distance = 0;
	for (int frame = 0; frame < 30 * 75; frame++) {
		input.loadTargetLong = state.contactAccelerationLong;
		auto step = StepPatchFrame(state, p, input);
		assert(step.valid);
		input.observedAccelerationLong = gravity;
		state.forward += input.observedAccelerationLong * input.dt;
		distance += state.forward * input.dt;
	}
	return distance;
}

static float BoostedClutchSlip(const Parameters& p, float grip)
{
	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = 1.0f / 75;
	input.integrate = input.drivetrain = input.engineOn = input.positivePowerAllowed = true;
	input.throttle = 1;
	input.boost = true;
	input.driveDirection = 1;
	input.normalAcceleration = 9.81f;
	input.motorcycleTractionControl = p.motorcycle ? 1.0f : 0;
	SetSupport(input, p, grip);
	float slipping = 0;
	for (int frame = 0; frame < 14 * 75; frame++) {
		input.loadTargetLong = state.contactAccelerationLong;
		assert(StepPatchFrame(state, p, input).valid);
		state.forward += input.observedAccelerationLong * input.dt;
		if (state.clutch > 0.95f && std::fabs(state.clutchSlipRPM) > 300) slipping += input.dt;
	}
	return slipping;
}

static void CheckFlywheel(Drivables::Config config)
{
	auto tuned = Drivables::BuildDynamicsParameters(config);
	float carFlywheel = 0.32f + tuned.engineTorque * 0.0002f;
	assert(!config.engineInertia && tuned.engineTorque == config.engineTorque);
	assert(std::fabs(tuned.engineInertia - kFlywheelSeconds * 2.0f * tuned.engineTorque / RPMToOmega(tuned.engineMaxRPM)) < 0.0001f);
	assert(tuned.engineInertia < carFlywheel * 0.5f);
	for (float invalid : {std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(), -1.0f}) {
		config.engineInertia = invalid;
		assert(Drivables::BuildDynamicsParameters(config).engineInertia == tuned.engineInertia);
	}
	config.engineInertia = carFlywheel;
	auto original = Drivables::BuildDynamicsParameters(config);
	assert(original.engineInertia == carFlywheel && original.engineTorque == tuned.engineTorque);
	float grip = config.gripHard;
	bool measured = config.supportRide && config.havokDrive && !config.nativeTyreCollision;
	auto before = RunDrive(original, grip, false, 0, 90, measured);
	auto after = RunDrive(tuned, grip, false, 0, 90, measured);
	assert(!before.bad && !after.bad && after.shifts == after.gear - 1);
	assert(after.gear == before.gear && after.gear >= (tuned.motorcycle ? 6u : 5u));
	assert(after.longestUpshift < before.longestUpshift * 0.90f);
	assert(std::fabs(after.speed / before.speed - 1) < 0.005f);
	assert(before.timeTo60Mph > 0 && after.timeTo60Mph > 0);
	assert(after.timeTo60Mph < before.timeTo60Mph);
	std::cout << tuned.engineTorque << " Nm, 0-60 mph " << before.timeTo60Mph << " -> " << after.timeTo60Mph
			  << " s, longest upshift " << before.longestUpshift << " -> " << after.longestUpshift << " s\n";
	if (config.boostOn) {
		auto rated = tuned;
		rated.clutchCapacity = tuned.engineTorque * kClutchRated;
		assert(tuned.clutchCapacity == tuned.engineTorque * tuned.boostTorque * kClutchBoosted);
		assert(BoostedClutchSlip(tuned, grip) < 1.5f && BoostedClutchSlip(rated, grip) > 4.0f);
	} else {
		assert(tuned.clutchCapacity == tuned.engineTorque * kClutchRated);
	}
	auto climb = RunDrive(tuned, grip, false, 0.2618f, 20, measured);
	auto prior = RunDrive(original, grip, false, 0.2618f, 20, measured);
	assert(!climb.bad && !prior.bad && climb.distance > prior.distance * 0.98f);
	if (tuned.motorcycle) {
		float level = PartThrottleDistance(original, grip, 0.4f, measured);
		assert(level > 100 && PartThrottleDistance(tuned, grip, 0.4f, measured) > level * 0.95f);
	} else {
		assert(PartThrottleDistance(tuned, grip, 0.6f, measured, 10, true) > 55);
		assert(PartThrottleDistance(tuned, grip, 0.7f, measured, 12, true) > 120);
	}
}

int main()
{
	auto profiles = ReadProfiles("config/NewVegasDrivables.ini");
	std::ifstream input("config/NewVegasDrivables.ini");
	Drivables::ConfigSource source;
	auto document = source.Read(input);
	Drivables::Config global;
	document.ApplyGlobals(global);
	std::map<std::string, Drivables::Config> loaded;
	for (const auto& raw : document.rawVehicles) {
		if (raw.section != "Vehicle4" && raw.section != "Vehicle33"
			&& raw.section != "Vehicle52" && raw.section != "Vehicle53") continue;
		auto config = document.AuthoredProfile(raw, global);
		loaded[raw.section] = Drivables::FinishLoadedProfile(raw.section.c_str(), config);
	}
	assert(!document.unknown && !document.invalid);
	for (const char* section : {"Vehicle4", "Vehicle33", "Vehicle52", "Vehicle53"})
		CheckFlywheel(loaded.at(section));
	const auto old = std::find_if(profiles.begin(), profiles.end(), [](const auto& profile) {
		return profile.section == "Vehicle4";
	});
	assert(old != profiles.end());
	const auto& oldConfig = loaded.at("Vehicle4");
	auto oldParameters = Drivables::BuildDynamicsParameters(oldConfig);
	BalancedMotorcycle::Check(oldParameters, oldConfig.gripHard);
	float baseline = RunDrive(oldParameters, oldConfig.gripHard, false, 0, 20).timeTo60Mph;
	assert(baseline > 0);
	auto baselineTurn = RunMotorcycleTurn(*old, oldParameters, oldConfig.gripHard, false, 15);
	unsigned checked = 0;
	for (const auto& profile : profiles) {
		if (profile.section != "Vehicle52" && profile.section != "Vehicle53") continue;
		const auto& config = loaded.at(profile.section);
		auto parameters = Drivables::BuildDynamicsParameters(config);
		float grip = config.gripHard;
		BalancedMotorcycle::Check(parameters, grip);
		assert(!config.numCompanions && !config.boostOn && config.cargoLimit == 5);
		assert(Drivables::HasVehicleStorage(config));
		auto top = RunDrive(parameters, grip, false, 0, 90);
		float sixty = top.timeTo60Mph;
		auto turn = RunMotorcycleTurn(profile, parameters, grip, false, 15);
		for (float load : {0.0f, 100.0f, 250.0f, 350.0f, 500.0f, 1000.0f, 2000.0f}) {
			::RiderFitness::Body body;
			body.load = load;
			auto fitness = ::RiderFitness::Evaluate({}, Drivables::RiderFitness::ReadProfile(config), body, nullptr);
			assert(fitness.refusal == ::RiderFitness::kNone);
			if (load <= 350) assert(fitness.topSpeed == 1 && fitness.accel == 1 && fitness.steer == 1);
			else assert(fitness.topSpeed >= .85f && fitness.accel >= .9f && fitness.steer >= .9f);
			auto loadedParameters = parameters;
			Drivables::RiderFitness::ScaleDynamics(loadedParameters, fitness);
			auto launch = RunDrive(loadedParameters, grip, false, 0, 10);
			assert(launch.bad == 0);
			if (load <= 350) {
				assert(launch.timeTo60Mph > 0 && launch.timeTo60Mph < baseline);
				assert(launch.speed > 26.8224f);
			}
		}
		assert(sixty > 0 && sixty < baseline && top.speed > 40 && top.speed < 54);
		assert(top.bad == 0 && turn.bad == 0 && turn.finalYaw < .01f && turn.finalLeft < .1f);
		assert(turn.yawAtRelease > baselineTurn.yawAtRelease * 1.4f && turn.peakYawAfterRelease < 1);
		assert(top.cruiseLimiterFraction < .05f);
		for (float surface : {config.gripHard, config.gripSoft, config.gripMetal, config.gripWood}) {
			for (float speed : {3.0f, 6.0f, 15.0f, 25.0f, 30.0f, 35.0f, 40.0f}) {
				for (bool powered : {false, true}) {
					auto response = RunMotorcycleTurn(profile, parameters, surface, powered, speed);
					assert(response.bad == 0 && response.finalYaw < .03f && response.finalLeft < .2f);
					assert(std::isfinite(response.peakLean) && response.peakLean < 1.3f);
				}
			}
		}
		auto looseTurn = RunMotorcycleTurn(profile, parameters, config.gripSoft, false, 15);
		auto oldLoose = RunMotorcycleTurn(*old, oldParameters, oldConfig.gripSoft, false, 15);
		assert(looseTurn.yawAtRelease > oldLoose.yawAtRelease * 1.4f);
		auto braking = RunBrake(parameters, grip, 26.8224f);
		assert(braking.bad == 0 && braking.speed < 10 && braking.distance > 0 && braking.distance < 90);
		std::cout << profile.section << " 0-60 " << sixty << "s; top "
				  << top.speed / .44704f << " mph; release yaw " << turn.yawAtRelease
				  << "; residual yaw " << turn.finalYaw << "; 60-0 distance " << braking.distance
				  << "m; 350 lb full performance; unlimited load; 56 surface/turn cases passed\n";
		++checked;
	}
	assert(checked == 2);
	std::cout << "original motorcycle 0-60 " << baseline << "s; release yaw " << baselineTurn.yawAtRelease << "; both light bikes passed\n";
}
