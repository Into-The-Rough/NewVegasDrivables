#define main FleetCalibrationMain
#include "FleetCalibration.cpp"
#undef main
#include <cassert>
#include "../drivables/ConfigDocument.h"
#include "../drivables/ProfileConfig.h"
#include "../dynamics/RiderFitnessPolicy.h"

namespace Drivables::RiderFitness {
	::RiderFitness::Profile ReadProfile(const Config& config);
	void ScaleDynamics(Parameters& parameters, const ::RiderFitness::Factors& factors);
}

static float Sixty(const Parameters& parameters, float friction)
{
	for (float time = .1f; time < 20; time += .1f) {
		if (RunDrive(parameters, friction, false, 0, time).speed >= 26.8224f) return time;
	}
	return 20;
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
		if (raw.section != "Vehicle4" && raw.section != "Vehicle52" && raw.section != "Vehicle53") continue;
		auto config = document.AuthoredProfile(raw, global);
		loaded[raw.section] = Drivables::FinishLoadedProfile(raw.section.c_str(), config);
	}
	assert(!document.unknown && !document.invalid);
	const auto old = std::find_if(profiles.begin(), profiles.end(), [](const auto& profile) {
		return profile.section == "Vehicle4";
	});
	assert(old != profiles.end());
	const auto& oldConfig = loaded.at("Vehicle4");
	auto oldParameters = Drivables::BuildDynamicsParameters(oldConfig);
	float baseline = Sixty(oldParameters, oldConfig.gripHard);
	auto baselineTurn = RunMotorcycleTurn(*old, oldParameters, oldConfig.gripHard, false, 15);
	unsigned checked = 0;
	for (const auto& profile : profiles) {
		if (profile.section != "Vehicle52" && profile.section != "Vehicle53") continue;
		const auto& config = loaded.at(profile.section);
		auto parameters = Drivables::BuildDynamicsParameters(config);
		float grip = config.gripHard;
		assert(!config.numCompanions && !config.boostOn && config.cargoLimit == 5);
		assert(Drivables::HasVehicleStorage(config));
		float sixty = Sixty(parameters, grip);
		auto top = RunDrive(parameters, grip, false, 0, 90);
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
				assert(Sixty(loadedParameters, grip) < baseline);
				assert(launch.speed > 26.8224f);
			}
		}
		assert(sixty < baseline && top.speed > 40 && top.speed < 54);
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
