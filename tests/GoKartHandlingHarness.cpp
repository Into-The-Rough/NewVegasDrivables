#define main FleetCalibrationMain
#include "FleetCalibration.cpp"
#undef main
#include "../drivables/VehicleAddonProfiles.h"
#include "../drivables/ProfileConfig.h"
#include <cassert>

void Log(const char*, ...) {}

struct PoweredTurn
{
	float slip = 0, beta = 0, speed = 0;
	unsigned bad = 0;
};

static PoweredTurn RunPoweredTurn(const Profile& profile, const Parameters& p, float mu, int hz)
{
	State state;
	Reset(state, p);
	FrameInput input;
	input.dt = 1.f / hz;
	input.integrate = input.drivetrain = input.positivePowerAllowed = input.engineOn = true;
	input.throttle = input.driveDirection = 1;
	SetSupport(input, p, mu);
	PoweredTurn result;
	float steer = 0;
	for (int frame = 0; frame < hz * 10; ++frame) {
		float speed = SteeringReferenceSpeed(state.forward, state.left);
		auto envelope = ResolveSteeringEnvelope(speed, Number(profile, "fSteerLateralG"),
			Number(profile, "fSteerHighSpeedG"), Number(profile, "fSteerBlendStart"),
			Number(profile, "fSteerBlendEnd"), 1);
		float limit = SpeedSensitiveSteeringLimit(speed, p.frontDistance + p.rearDistance,
			envelope.lateralG, Number(profile, "SteerMax"), Number(profile, "SteerMin"));
		float demand = frame >= hz * 3 && frame < hz * 7 ? .6f : 0;
		steer = AdvanceDigitalSteering(steer, demand, Number(profile, "fRackInputRate"),
			Number(profile, "fRackCenterRate"), input.dt, limit);
		steer = Clamp(steer, -limit, limit);
		input.steering = steer * .0174532925f;
		input.loadTargetLong = state.contactAccelerationLong;
		input.loadTargetLat = state.contactAccelerationLat;
		if (!StepFrame(state, p, input)) ++result.bad;
		if (frame >= hz * 3 && frame < hz * 7) {
			result.beta = std::max(result.beta, std::fabs(std::atan2(state.left, state.forward)) * 57.29578f);
			for (int w = 2; w < 4; ++w)
				result.slip = std::max(result.slip, std::fabs(state.patch[w].wheelOmega * p.wheelRadiusR
					- state.patch[w].velocityLong));
		}
	}
	result.speed = state.forward;
	result.bad += state.nanCount + state.negativeLoadCount + state.capacityCount;
	return result;
}

int main()
{
	using namespace Drivables;
	const char* path = "mod/config/NewVegasDrivables/addons/racing.karts/vehicles.ini";
	auto profiles = ReadProfiles(path);
	assert(profiles.size() == 8);
	for (const auto& profile : profiles) {
		VehiclePacks::Vehicle vehicle{profile.section, path, {}};
		for (const auto& field : profile.value)
			vehicle.fields.push_back({path, profile.section, field.first, field.second, 0});
		Config c;
		UInt32 base = 0;
		std::vector<VehiclePacks::Diagnostic> errors;
		bool built = VehicleAddons::Build(vehicle, Config(), [](const std::string& form, const char*) {
			return 0x01000000UL | std::strtoul(form.c_str() + form.find('|') + 1, nullptr, 16);
		}, base, c, errors);
		for (const auto& error : errors) std::cerr << error.key << ": " << error.message << '\n';
		assert(built && errors.empty());
		auto p = BuildDynamicsParameters(c);
		assert(c.boostOn && std::fabs(p.boostTorque - 1.6f) < .001f);
		assert(c.boostDrain == 25 && c.boostRecharge == 10 && c.boostResume == 25);
		Config old = c;
		old.qualifiedForms = false;
		old.tractionControl = false;
		auto oldTurn = RunPoweredTurn(profile, BuildDynamicsParameters(old), c.gripSoft, 75);
		printf("%s old tune: slip %.2f m/s, beta %.2f deg\n", profile.section.c_str(), oldTurn.slip, oldTurn.beta);
		assert(p.engineTorque == 28 && p.tractionControl && p.gearCount == 1);
		auto bench = BuildParameters(profile, c.qualifiedForms);
		assert(bench.engineTorque == p.engineTorque && bench.engineInertia == p.engineInertia);
		assert(bench.engineFriction == p.engineFriction && bench.engineFrictionRPM == p.engineFrictionRPM);
		assert(bench.engineIdleTorque == p.engineIdleTorque && bench.engineIdleGain == p.engineIdleGain);
		assert(std::fabs(p.engineInertia - (0.32f + 28 * 0.0002f) * (28.0f / 110.0f)) < 0.0001f);
		assert(NetEngineTorque(p, 5000, 1, false) > 15);
		assert(c.seatFwdOffset < c.driverSeatFwd - 30);
		assert(c.seatZOffset + c.camOffsetZ >= -10 && c.seatZOffset + c.camOffsetZ <= 10);
		for (float mu : {c.gripHard, c.gripSoft}) {
			auto normalBurst = RunDrive(p, mu, false, 0, 4);
			auto boostBurst = RunDrive(p, mu, true, 0, 4);
			printf("%s mu %.2f four-second burst normal/boost %.2f/%.2f m/s distance %.2f/%.2f faults %u/%u\n",
				profile.section.c_str(), mu, normalBurst.speed, boostBurst.speed, normalBurst.distance,
				boostBurst.distance, normalBurst.bad, boostBurst.bad);
			assert(!normalBurst.bad && !boostBurst.bad && boostBurst.speed > normalBurst.speed
				&& boostBurst.distance > normalBurst.distance * 1.05f);
			auto launch = RunDrive(p, mu, false, 0, 10);
			auto top = RunDrive(p, mu, false, 0, 60);
			auto brake = RunBrake(p, mu, 15);
			printf("%s mu %.2f launch %.2f top %.2f brake %.2f faults %u/%u/%u\n",
				profile.section.c_str(), mu, launch.speed, top.speed, brake.distance, launch.bad, top.bad, brake.bad);
			assert(!launch.bad && !top.bad && !brake.bad);
			assert(launch.speed > 9 && top.speed > 20 && top.speed < 25 && brake.distance < 18);
			for (int hz : {30, 75, 144}) {
				auto turn = RunPoweredTurn(profile, p, mu, hz);
				printf("  %d Hz powered turn slip %.2f m/s beta %.2f deg final %.2f faults %u\n",
					hz, turn.slip, turn.beta, turn.speed, turn.bad);
				assert(!turn.bad);
				assert(turn.slip < 3 && turn.beta < 12 && turn.speed > 8);
				assert(turn.slip < oldTurn.slip * .25f);
			}
		}
	}
	Config legacy;
	legacy.engineTorque = 28;
	assert(BuildDynamicsParameters(legacy).engineTorque == 110);
	legacy.engineTorque = 228;
	auto car = BuildDynamicsParameters(legacy);
	assert(car.engineTorque == 228 && car.engineFriction == 24 && car.engineFrictionRPM == 18);
	legacy.bicycle = legacy.motorcycle = 1;
	legacy.engineTorque = 100;
	auto bike = BuildDynamicsParameters(legacy);
	assert(bike.engineTorque == 100 && std::fabs(bike.engineFriction - 24 * 100.0f / 110.0f) < 0.0001f
		&& std::fabs(bike.engineFrictionRPM - 18 * 100.0f / 110.0f) < 0.0001f);
	puts("kart production profiles and drivetrain passed; legacy car calibration retained");
}
