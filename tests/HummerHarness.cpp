#define main FleetCalibrationMain
#include "FleetCalibration.cpp"
#undef main
#include "../drivables/ConfigKeys.h"
#include "../drivables/ProfileConfig.h"
#include "../dynamics/TyrePatch.h"
#include "../dynamics/HavokBody.h"
#include "../dynamics/SuspensionContactShadow.h"
#include "../drivables/VehicleGlass.h"
#include <cassert>

void Log(const char*, ...) {}

int main()
{
	using namespace Drivables;
	auto profiles = ReadProfiles("config/NewVegasDrivables.ini");
	auto it = std::find_if(profiles.begin(), profiles.end(), [](const Profile& p) { return p.section == "Vehicle46"; });
	assert(it != profiles.end());
	Config c;
	for (const auto& key : it->value) {
		if (key.first == "sForm") continue;
		bool known = false;
		assert(ApplyKey(c, key.first, key.second, true, &known) && known);
	}
	assert(c.monsterTruck && c.hullHealth == 16000 && !c.tyrePop && c.glassShatter);
	assert(!c.nativeTyreCollision && c.supportRide && !c.suspensionContactAuthority);
	assert(c.allWheelDrive && c.tractionControl);
	assert(c.hkHeaveGain == Config().hkHeaveGain && c.wheelPresentationCap == Config().wheelPresentationCap && c.baseRest == Config().baseRest);
	assert(!Config().nativeTyreCollision && ConfigValueValid("bNativeTyreCollision", "1"));
	for (const char* invalid : {"2", "-1", "nan", "1x"}) assert(!ConfigValueValid("bNativeTyreCollision", invalid));
	assert(VehicleGlass::UsesMeshPicking(0xAB000CDA));
	assert(VehicleGlass::BitForShape("HummerGlassFront") == VehicleGlass::kPrimary);
	assert(VehicleGlass::BitForShape("HummerGlassRearRight") == VehicleGlass::kRearRight);
	assert(c.numCompanions == 3 && c.fuelCap == 400);
	for (int wheel = 0; wheel < 4; ++wheel) {
		float rest = wheel < 2 ? c.restLenF : c.restLenR;
		float radius = wheel < 2 ? c.wheelRadF : c.wheelRadR;
		float floor = wheel < 2 ? c.wheelUpF : c.wheelUpR;
		float up = wheel < 2 ? c.wheelTravelUpF : c.wheelTravelUpR;
		float down = wheel < 2 ? c.wheelTravelDownF : c.wheelTravelDownR;
		float neutral = -rest + 58 - radius;
		assert(std::fabs(floor - (neutral - down)) < .001f);
		for (float parkedTravel : {0.f, 1.f, 6.36f}) {
			float parked = neutral + parkedTravel;
			for (float lengthDelta : {-35.f, -10.f, 0.f, 10.f, 30.f}) {
				float target = HavokBody::MountWheelTarget(parked, rest,
					rest + lengthDelta, c.hkTravelGain, false);
				float bounded = HavokBody::ClampWheelPresentationFloor(target, floor);
				auto visual = SuspensionContactShadow::ClampRenderTravel(bounded - neutral, up, down);
				assert(visual.valid);
				float expected = std::max(-down, std::min(up, parkedTravel - lengthDelta));
				assert(std::fabs(visual.applied - expected) < .001f);
			}
		}
	}
	assert(ConfigValueValid("fHullHealth", "16000"));
	for (const char* invalid : {"0", "-1", "nan", "inf", "16000x"}) assert(!ConfigValueValid("fHullHealth", invalid));
	assert(!ConfigValueValid("bMonsterTruck", "2"));
	assert(GetVehicleTorqueLimits(Config()).maximum == 1000);
	Parameters p = BuildDynamicsParameters(c);
	assert(p.engineTorque == 3200 && p.mass == 5500 && !p.bicycle && !p.motorcycle);
	assert(p.allWheelDrive && p.tractionControl);
	auto launch = RunDrive(p, c.gripHard, false, 0, 10);
	auto top = RunDrive(p, c.gripHard, false, 0, 60);
	auto hill = RunDrive(p, c.gripHard, false, .55f, 10);
	auto brake = RunBrake(p, c.gripHard, 20);
	auto turn = RunTurn(*it, p, c.gripHard, 15, 1);
	printf("hummer: 10s %.2f m/s, top %.2f m/s, 31.5-degree hill %.2f m/s, brake %.2f m, turn %.2fg; faults %u/%u/%u/%u/%u\n",
		launch.speed, top.speed, hill.speed, brake.distance, turn.peakG, launch.bad, top.bad, hill.bad, brake.bad, turn.bad);
	assert(!launch.bad && !top.bad && !hill.bad && !brake.bad && !turn.bad);
	assert(launch.speed > 20 && top.speed > 36 && top.speed < 44 && hill.speed > 5);
	assert(top.cruiseLimiterFraction < .05f && top.maxRPM < p.engineMaxRPM * 1.081f);
	assert(brake.distance < 35);
	float offset[TyrePatch::kMaxSamples];
	int count = TyrePatch::Offsets(TyrePatch::HalfLength(c.wheelRadF, c.hkPatchFraction), c.hkPatchSamples, offset);
	assert(count == 5);
	float leading = c.dynamicsFrontDistance + *std::max_element(offset, offset + count);
	assert(leading > 190 && leading - 153 > 35);
	float z[5] = {0, 0, 0, 80, 0}; bool hit[5] = {true, true, true, true, true};
	assert(TyrePatch::Envelope(z, hit, count, 0) == 80);
	puts("hummer config, production drivetrain, steep grade, braking and leading tyre support passed");
}
