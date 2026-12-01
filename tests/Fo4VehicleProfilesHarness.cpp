#include "../drivables/ConfigDocument.h"
#include "../drivables/ProfileConfig.h"

#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <fstream>

static unsigned diagnostics = 0;

void Log(const char* format, ...)
{
	++diagnostics;
	va_list args;
	va_start(args, format);
	vprintf(format, args);
	va_end(args);
	putchar('\n');
}

static void Drive(const Drivables::Config& config, float grade)
{
	using namespace DrivingDynamics;
	Parameters parameters = Drivables::BuildDynamicsParameters(config);
	assert(parameters.differentialSteering);
	assert(parameters.mass == config.mass);
	State state;
	Reset(state, parameters);
	FrameInput input;
	input.drivetrain = input.integrate = input.engineOn = input.positivePowerAllowed = true;
	input.throttle = input.driveDirection = 1;
	input.dt = 1.0f / 60.0f;
	input.gradeAcceleration = -9.81f * std::sin(grade * 0.0174532925f);
	input.normalAcceleration = 9.81f * std::cos(grade * 0.0174532925f);
	for (unsigned wheel = 0; wheel < kPatchCount; ++wheel) {
		input.hit[wheel] = input.supported[wheel] = input.longitudinalEnabled[wheel] = true;
		input.support[wheel] = 1;
		input.surfaceFriction[wheel] = config.gripSoft;
		input.freeRolling[wheel] = false;
	}
	for (unsigned frame = 0; frame < 1500; ++frame) {
		input.loadTargetLong = state.contactAccelerationLong;
		StepFrame(state, parameters, input);
		assert(std::isfinite(state.forward) && std::isfinite(state.engineOmega));
		assert(state.gear >= 1 && state.gear <= parameters.gearCount);
	}
	printf("%s: %.0f degree grade, %.2f m/s, gear %u\n", config.promptText, grade, state.forward, state.gear);
	assert(state.forward > 0.25f);
	if (grade == 0) {
		input.throttle = 0;
		input.brake = 1;
		for (unsigned frame = 0; frame < 600; ++frame) {
			input.loadTargetLong = state.contactAccelerationLong;
			StepFrame(state, parameters, input);
		}
		assert(std::isfinite(state.forward) && std::fabs(state.forward) < 0.2f);
	}
}

int main(int argc, char** argv)
{
	assert(argc == 2);
	std::ifstream file(argv[1]);
	assert(file.is_open());
	Drivables::ConfigSource source;
	auto document = source.Read(file);
	Drivables::Config global;
	document.ApplyGlobals(global);
	unsigned found = 0;
	for (const auto& raw : document.rawVehicles) {
		if (raw.section != "Vehicle41" && raw.section != "Vehicle42") continue;
		const bool tank = raw.section == "Vehicle41";
		const unsigned priorDiagnostics = diagnostics;
		std::string plugin;
		UInt32 local = 0;
		assert(document.VehicleSpec(raw, plugin, local));
		assert(plugin == "New Vegas Drivables.esm" && local == (tank ? 0xC6F : 0xC72));
		auto config = Drivables::FinishLoadedProfile(raw.section.c_str(), document.AuthoredProfile(raw, global));
		assert(diagnostics == priorDiagnostics);
		assert(config.oneBody && config.havokDrive && config.nodeWheels && config.tracked);
		assert(!config.creatureAnims && !config.boat && !config.driveByWeapons && !config.tyrePop);
		assert(config.hulkLow == (tank ? 0xC70 : 0xC73));
		assert(config.weaponLow == (tank ? 0xC71 : 0));
		assert(config.flamerLow == (tank ? 0xC74 : 0));
		assert(config.turretYawMax == (tank ? 120.0f : 180.0f));
		assert(Drivables::UsesTankTurret(config) == tank);
		assert(config.numCompanions == (tank ? 1u : 0u));
		assert(!config.requireCompanionGunner);
		assert(config.passengerSeats[0].enclosed == tank);
		for (float grade : {0.0f, 10.0f, 20.0f}) Drive(config, grade);
		++found;
	}
	assert(found == 2);
	puts("FO4 profiles: production parser, tracked launch, grades and braking passed");
}
