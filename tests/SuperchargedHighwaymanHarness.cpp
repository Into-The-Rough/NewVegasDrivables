#include "drivables/ConfigDocument.h"
#include "drivables/ProfileConfig.h"
#include "drivables/VehicleAddonParts.h"
#include "drivables/VehicleProfiles.h"
#include "dynamics/VehiclePresentation.h"
#include "dynamics/CarTransitionProfile.h"
#include <cassert>
#include <cmath>
#include <fstream>
#include <cstdio>

int main()
{
	std::ifstream input("config/NewVegasDrivables.ini");
	Drivables::ConfigSource source;
	auto document = source.Read(input);
	Drivables::Config global, rusty, charged;
	document.ApplyGlobals(global);
	unsigned found = 0;
	for (const auto& raw : document.rawVehicles) {
		if (raw.section != "Vehicle13" && raw.section != "Vehicle57") continue;
		auto loaded = Drivables::FinishLoadedProfile(raw.section.c_str(), document.AuthoredProfile(raw, global));
		(raw.section == "Vehicle13" ? rusty : charged) = loaded;
		++found;
	}
	assert(found == 2 && !document.invalid && !document.unknown);
	auto normal = Drivables::BuildDynamicsParameters(rusty);
	auto supercharged = Drivables::BuildDynamicsParameters(charged);
	assert(normal.engineTorque == 220 && supercharged.engineTorque == 440);
	assert(normal.engineIdleRPM == supercharged.engineIdleRPM && normal.engineMaxRPM == supercharged.engineMaxRPM);
	assert(normal.boostTorque == supercharged.boostTorque && normal.gearCount == supercharged.gearCount);
	assert(rusty.topSpeed == charged.topSpeed && normal.finalDrive == supercharged.finalDrive);
	for (unsigned gear = 0; gear < normal.gearCount; ++gear) assert(normal.gearRatio[gear] == supercharged.gearRatio[gear]);
	for (float rpm = normal.engineIdleRPM; rpm <= normal.engineMaxRPM; rpm += 100) {
		float omega = DrivingDynamics::RPMToOmega(rpm);
		float original = normal.engineTorque * DrivingDynamics::TorqueCurve(normal, omega) * omega;
		float reward = supercharged.engineTorque * DrivingDynamics::TorqueCurve(supercharged, omega) * omega;
		assert(std::fabs(reward / original - 2) < 1e-6f);
	}
	constexpr unsigned normalForm = 0x01000B03, chargedForm = 0x0124BA75;
	assert(Drivables::BuiltinVehicleLow(chargedForm) == VehiclePresentation::kSuperchargedHighwayman);
	assert(CarTransitionProfile::Find(VehiclePresentation::kSuperchargedHighwayman) == CarTransitionProfile::kHighwayman);
	using namespace Drivables::VehicleAddonParts;
	assert(FindBonnetProfile(chargedForm) == FindBonnetProfile(normalForm));
	assert(FindBootProfile(chargedForm) == FindBootProfile(normalForm));
	assert(FindBumperProfile(chargedForm) == FindBumperProfile(normalForm));
	assert(FindDoorProfile(chargedForm) == FindDoorProfile(normalForm));
	assert(FindRearLightProfile(chargedForm) == FindRearLightProfile(normalForm));
	assert(!FindBonnetProfile(0x4224BA75));
	std::puts("Supercharged Highwayman: distinct identity, twice gross horsepower across RPM curve, original gearing, parts and transitions passed");
}
