"""Insane Mode: vehicle classification, air cap, overdrive, erratic steer, free-for-all targeting and runtime wiring."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]

fixture = r"""
#include <cassert>
#include <cmath>
#include <cstdio>
#include "dynamics/InsaneModePolicy.h"

using namespace InsaneModePolicy;

int main()
{
	//classification keeps fast, heavy, air and comedy rides eligible and drops water, runway, mount and novelty bounce rigs
	VehicleTraits fast;
	fast.topSpeed = 1400;
	fast.mass = 1300;
	assert(ClassifyVehicle(fast) == Tier::Fast);

	VehicleTraits tank;
	tank.tank = true;
	tank.mass = 9000;
	assert(ClassifyVehicle(tank) == Tier::Heavy);

	VehicleTraits monster;
	monster.monsterTruck = true;
	monster.mass = 4500;
	assert(ClassifyVehicle(monster) == Tier::Heavy);

	VehicleTraits vertibird;
	vertibird.vtol = true;
	assert(ClassifyVehicle(vertibird) == Tier::Air);

	VehicleTraits golfCart;
	golfCart.topSpeed = 520;
	golfCart.mass = 450;
	assert(ClassifyVehicle(golfCart) == Tier::Comedy);

	VehicleTraits bicycle;
	bicycle.bicycle = true;
	bicycle.topSpeed = 700;
	assert(ClassifyVehicle(bicycle) == Tier::Comedy);

	VehicleTraits motorcycle;
	motorcycle.bicycle = true;
	motorcycle.motorcycle = true;
	motorcycle.topSpeed = 1600;
	assert(ClassifyVehicle(motorcycle) == Tier::Fast);

	VehicleTraits boat;
	boat.boat = true;
	assert(ClassifyVehicle(boat) == Tier::Count);

	VehicleTraits plane;
	plane.fixedWing = true;
	assert(ClassifyVehicle(plane) == Tier::Count);

	VehicleTraits horse;
	horse.livingMount = true;
	assert(ClassifyVehicle(horse) == Tier::Count);

	VehicleTraits hopper;
	hopper.hopper = true;
	assert(ClassifyVehicle(hopper) == Tier::Count);

	VehicleTraits trailer;
	trailer.trailer = true;
	assert(ClassifyVehicle(trailer) == Tier::Count);

	VehicleTraits bucketLoader;
	bucketLoader.industrialMachine = true;
	assert(ClassifyVehicle(bucketLoader) == Tier::Count);

	assert(kMaxActive == 4 && kMaxAirActive == 1 && kRecycleDistance > kGroundSpawnReach && kAirRecycleDistance > kAirSpawnReach);

	//air cap blocks new air spawns once kMaxAirActive are already up
	bool all[4] = {true, true, true, true};
	for (uint32_t r = 0; r < 200; ++r)
		assert(PickTier(r, kMaxAirActive, all) != Tier::Air);

	//pursuit tuning never brakes for obstacles and never lifts off throttle in corners
	AiSteering::PursuitTuning t = PursuitTuning(ReinLaw::Turn{}, false);
	assert(t.avoidBrake == 0.0f && t.avoidBrakeClear == 0.0f);
	assert(t.throttleSteerLift == 0.0f && t.throttleFloor >= 0.8f && t.rushThrottle == 1.0f);
	AiSteering::PursuitTuning airT = PursuitTuning(ReinLaw::Turn{}, true);
	assert(airT.stuckSpeed == 0.0f && airT.maxStrikes >= (1 << 20));

	//erratic steer stays zero at low unstuck speeds and bounded at high speeds
	assert(ErraticSteer(1234, 5.0f, 1.0f) == 0.0f);
	bool seenNonZero = false;
	for (int i = 0; i < 400; ++i) {
		float s = ErraticSteer(0xBEEFu, i * 0.05f, 25.0f);
		assert(std::isfinite(s) && s >= -0.45f && s <= 0.45f);
		if (std::fabs(s) > 0.2f) seenNonZero = true;
	}
	assert(seenNonZero);

	//overdrive forces boost, raises torque/rev ceiling, and cuts drag for 1.5x top speed
	DrivingDynamics::Parameters p;
	float baseTorque = p.engineTorque;
	float baseMaxRPM = p.engineMaxRPM;
	float baseDrag = p.aeroDrag;
	bool boost = false;
	ApplyOverdrive(p, boost);
	assert(boost);
	assert(std::fabs(p.engineTorque - baseTorque * kTorqueScale) < 1e-3f);
	assert(std::fabs(p.engineMaxRPM - baseMaxRPM * kSpeedScale) < 1e-2f);
	assert(std::fabs(p.aeroDrag - baseDrag / (kSpeedScale * kSpeedScale)) < 1e-4f);
	assert(p.clutchCapacity >= p.engineTorque * p.boostTorque * 1.24f);

	//free-for-all target distribution covers player, rival and npc
	int counts[3] = {};
	for (uint32_t r = 0; r < 100; ++r) {
		TargetKind k = PickTargetKind(r, true, true, true);
		assert(k != TargetKind::None);
		counts[(int)k]++;
	}
	assert(counts[0] == 45 && counts[1] == 35 && counts[2] == 20);
	assert(PickTargetKind(99, false, false, false) == TargetKind::None);

	std::printf("insane mode policy: classification, air cap, pursuit, erratic steer, overdrive and targeting passed\n");
}
"""

def flat(rel):
    return " ".join((root / rel).read_text(encoding="utf-8-sig").split())

driveby = flat("drivables/DriveBy.cpp")
assert "kMaxStates = kMaxAiSessions" in driveby
assert "InsaneMode::OwnsVehicle" in driveby
assert "void Forget(UInt32 vehID)" in driveby
assert "s_states[i].stamp < s_states[slot].stamp" in driveby

hostility = flat("drivables/Hostility.cpp")
assert "InsaneMode::HostilePair(actorID, otherID)" in hostility

nav = flat("drivables/RideNavigation.cpp")
assert "InsaneModePolicy::PursuitTuning" in nav
assert "InsaneMode::ErraticSteer" in nav

traffic = flat("drivables/Traffic.cpp")
assert "FindCloseSpawn" in traffic
assert "RoadSpawnPoint(pc, at, bearing, false, false, base, reach, false, false)" in traffic
assert "InsaneMode::ForgetRef(refID)" in traffic
assert "if (InsaneMode::Active()) return;" in traffic
assert "car.questID == InsaneMode::kQuestTag" in traffic

encounters = flat("drivables/Encounters.cpp")
assert "if (InsaneMode::Active()) return;" in encounters

core = flat("Drivables.cpp")
assert "InsaneMode::ApplyOverdrive(s_vehRefID, p, boost)" in core
assert "InsaneMode::Update(dt)" in core
assert "InsaneMode::OnWorldReset(loadingSave)" in core
assert "SetRideHuntTarget" in core
assert "bank->navigation.pursuit.phase = AiSteering::kDriving;" in core

world = flat("drivables/WorldPage.cpp")
assert "Insane mode (cheat)" in world
assert "kInsaneMode" in world

menu = flat("drivables/ConfigMenu.cpp")
assert "INSANE MODE (UNOFFICIAL CHEAT)" in menu
assert "UNLEASH CHAOS" in menu
assert "DrawInsanePrompt" in menu

vcxproj = (root / "DrivablesNVSE.vcxproj").read_text(encoding="utf-8-sig")
assert r"drivables\InsaneMode.cpp" in vcxproj
assert r"drivables\InsaneMode.h" in vcxproj
assert r"dynamics\InsaneModePolicy.h" in vcxproj

with TemporaryDirectory() as directory:
    src = Path(directory) / "insane_mode_test.cpp"
    exe = Path(directory) / "insane_mode_test"
    src.write_text(fixture)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined", "-I", str(root), str(src), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
