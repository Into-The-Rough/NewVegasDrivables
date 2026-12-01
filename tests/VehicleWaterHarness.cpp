#include "../drivables/VehicleWater.h"
#include "../drivables/Config.h"
#include <cassert>
#include <cstdio>
#include <limits>

static VehicleWater::Result Tick(VehicleWater::State& state, float fraction,
	float seconds)
{
	VehicleWater::Result result;
	while (seconds > 0) {
		float dt = seconds > 0.05f ? 0.05f : seconds;
		VehicleWater::Result step = VehicleWater::Update(state, fraction, dt);
		result.floodStarted = result.floodStarted || step.floodStarted;
		result.recovered = result.recovered || step.recovered;
		result.destroy = result.destroy || step.destroy;
		seconds -= dt;
	}
	return result;
}

int main()
{
	using namespace VehicleWater;
	Drivables::Config car;
	assert(Drivables::UsesHullWaterDamage(car));
	Drivables::Config aircraft = car;
	//the vertibird retains the motorcycle drivetrain flag
	aircraft.motorcycle = 1;
	aircraft.hoverBike = aircraft.hoverRigidFlight = aircraft.rotorcraftPresentation = 1;
	assert(Drivables::UsesHullWaterDamage(aircraft));
	aircraft.rotorcraftPresentation = 0;
	assert(Drivables::UsesHullWaterDamage(aircraft));
	aircraft.hoverRigidFlight = 0;
	assert(Drivables::UsesHullWaterDamage(aircraft));
	car.motorcycle = 1;
	assert(Drivables::UsesHullWaterDamage(car));
	//vehicle4 uses both the bicycle rig and motorcycle drivetrain flags
	car.bicycle = 1;
	assert(Drivables::UsesHullWaterDamage(car));
	car.humanPowered = 1;
	assert(Drivables::UsesHullWaterDamage(car));
	assert(!Drivables::IsMotorized(car));
	car.humanPowered = 0;
	car.motorcycle = 0;
	assert(Drivables::UsesHullWaterDamage(car));
	assert(!Drivables::IsMotorized(car));
	car.bicycle = 0;
	car.livingMount = 1;
	assert(!Drivables::UsesHullWaterDamage(car));
	car.livingMount = 0;
	car.bicycle = car.humanPowered = 1;
	assert(Drivables::UsesHullWaterDamage(car));
	car.bicycle = 0;
	assert(Drivables::UsesHullWaterDamage(car));
	car.livingMount = 1;
	assert(!Drivables::UsesHullWaterDamage(car));
	assert(SubmersionFraction(0, -100, 100) == 0.5f);
	assert(SubmersionFraction(-200, -100, 100) == 0);
	assert(SubmersionFraction(200, -100, 100) == 1.0f);
	assert(SubmersionFraction(0, 2, 2) < 0);
	assert(SubmersionFraction(std::numeric_limits<float>::quiet_NaN(), 0, 1) < 0);

	short bounds[6] = { -100, -50, -25, 100, 50, 75 };
	float identity[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	float minZ = 0, maxZ = 0;
	assert(WorldVerticalBounds(bounds, identity, 10, 2, minZ, maxZ));
	assert(minZ == -40 && maxZ == 160);
	float roll90[9] = { 1, 0, 0, 0, 0, -1, 0, 1, 0 };
	assert(WorldVerticalBounds(bounds, roll90, 10, 1, minZ, maxZ));
	assert(minZ == -40 && maxZ == 60);

	State shallow;
	assert(!Tick(shallow, 0.59f, 2.0f).floodStarted);
	assert(!shallow.flooded);
	State flood;
	assert(!Tick(flood, 0.60f, 0.45f).floodStarted);
	assert(Tick(flood, 0.60f, 0.10f).floodStarted);
	assert(flood.flooded);
	assert(!Tick(flood, 0.60f, 1.0f).floodStarted);
	assert(!Tick(flood, 0.50f, 3.0f).recovered);
	assert(flood.flooded);
	assert(Tick(flood, 0.44f, 0.05f).recovered);
	assert(!flood.flooded);

	State death;
	MarkFlooded(death);
	assert(!Tick(death, 0.92f, 1.45f).destroy);
	assert(Tick(death, 0.92f, 0.10f).destroy);
	State interrupted;
	MarkFlooded(interrupted);
	assert(!Tick(interrupted, 0.92f, 1.0f).destroy);
	assert(!Tick(interrupted, 0.80f, 0.1f).destroy);
	assert(!Tick(interrupted, 0.92f, 1.0f).destroy);
	assert(Tick(interrupted, 0.92f, 0.55f).destroy);
	State missingWater;
	MarkFlooded(missingWater);
	assert(!Tick(missingWater, 1, 1).destroy);
	assert(!Update(missingWater, -1, 0).destroy);
	assert(missingWater.flooded && missingWater.destroyTime == 0);
	assert(!Tick(missingWater, 1, 1).destroy);
	assert(Tick(missingWater, 1, 0.55f).destroy);

	//drvvertibird's authored obnd, independent of rotor wash particle bounds
	short birdBounds[6] = { -613, -650, -243, 318, 650, 314 };
	assert(WorldVerticalBounds(birdBounds, identity, 0, 1, minZ, maxZ));
	State skim;
	assert(!Tick(skim, SubmersionFraction(-230, minZ, maxZ), 5).floodStarted);
	State bird;
	assert(Tick(bird, SubmersionFraction(110, minZ, maxZ), 0.6f).floodStarted);
	assert(!Tick(bird, SubmersionFraction(110, minZ, maxZ), 2).destroy);
	assert(!Tick(bird, SubmersionFraction(320, minZ, maxZ), 1.4f).destroy);
	assert(Tick(bird, SubmersionFraction(320, minZ, maxZ), 0.2f).destroy);

	std::puts("vehicle water passed");
}
