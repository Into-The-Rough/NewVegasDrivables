#include "../drivables/VehicleDamageFx.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

static float Tick(VehicleDamageFx::ExposedEngineSmokeState& state,
	bool enabled, bool engineOn, float health, float seconds)
{
	float scale = state.scale;
	while (seconds > 0) {
		float dt = seconds > 0.05f ? 0.05f : seconds;
		VehicleDamageFx::ExposedEngineSmokeInput input;
		input.dt = dt;
		input.enabled = enabled;
		input.engineOn = engineOn;
		input.healthFraction = health;
		scale = VehicleDamageFx::UpdateExposedEngineSmoke(state, input);
		seconds -= dt;
	}
	return scale;
}

int main()
{
	using VehicleDamageFx::FlameContactState;
	using VehicleDamageFx::FlameContactResult;
	using VehicleDamageFx::RegisterFlameContact;
	using VehicleDamageFx::FlamePulseDamage;
	using VehicleDamageFx::FlameBurnResult;
	using VehicleDamageFx::UpdateFlameBurn;
	using VehicleDamageFx::IgniteFlame;
	using VehicleDamageFx::ExtinguishFlame;
	using VehicleDamageFx::kFlameBurnMs;
	using VehicleDamageFx::kFlameBurnRefreshMs;
	using VehicleDamageFx::kFlameCookOffMs;
	using VehicleDamageFx::kFlameChainIntervalMs;
	{
		FlameContactState flame;
		assert(VehicleDamageFx::CriticalFireDamage(flame, 1000, 1600, 1600, 1300) == 1300);
		assert(!flame.burning);
		assert(VehicleDamageFx::CriticalFireDamage(flame, 1000, 300, 1600, 60) == 60);
		assert(flame.criticalFire && flame.criticalSeconds == 8.0f);
		assert(VehicleDamageFx::CriticalFireDamage(flame, 1001, 240, 1600, 500) == 239);
		assert(flame.criticalSeconds == 8.0f);
		assert(VehicleDamageFx::CriticalFireDamage(flame, 1002, 1, 1600, 500) == 0);
		FlameBurnResult repaired = UpdateFlameBurn(flame, 1050, 0.05f, 1600, 1600);
		assert(repaired.ended && !flame.criticalFire && !flame.burning);
		assert(VehicleDamageFx::CriticalFireDamage(flame, 1100, 1600, 1600, 5000) == 1599);
		assert(flame.burning && flame.criticalSeconds == 8.0f);
	}
	for (float hz : {30.0f, 60.0f, 120.0f}) {
		FlameContactState flame;
		float health = 1600 - VehicleDamageFx::CriticalFireDamage(flame,
			0xFFFFFF00u, 1600, 1600, 1360);
		float elapsed = 0;
		bool exploded = false, sawShader = false;
		for (unsigned int frame = 1; frame <= static_cast<unsigned int>(hz * 9); frame++) {
			float dt = 1.0f / hz;
			unsigned int now = 0xFFFFFF00u + static_cast<unsigned int>(frame * 1000 / hz);
			FlameBurnResult burn = UpdateFlameBurn(flame, now, dt, health, 1600);
			health -= burn.damage;
			elapsed += dt;
			assert(health >= 1 && !burn.ended);
			sawShader |= burn.shaderSeconds > 0;
			//more bullets and neighbouring blasts cannot reset the escape window
			if (frame % 7 == 0) {
				float remaining = flame.criticalSeconds;
				health -= VehicleDamageFx::CriticalFireDamage(flame, now, health, 1600, 100);
				assert(flame.criticalSeconds == remaining);
			}
			if (burn.cookOff) { exploded = true; break; }
		}
		assert(exploded && sawShader && elapsed >= 7.99f && elapsed <= 8.04f);
	}
	{
		FlameContactState flame;
		VehicleDamageFx::IgniteCriticalFire(flame, 1000);
		UpdateFlameBurn(flame, 100000, 0, 1, 1600);
		assert(flame.criticalSeconds == 8.0f);
		UpdateFlameBurn(flame, 100001, std::numeric_limits<float>::quiet_NaN(), 1, 1600);
		assert(flame.criticalSeconds == 8.0f);
		UpdateFlameBurn(flame, 100002, 50, 1, 1600);
		assert(flame.criticalSeconds > 7.89f);
		ExtinguishFlame(flame);
		assert(!flame.criticalFire && flame.criticalSeconds == 0);
	}
	{
		//vanilla flamer, eight shots a second
		FlameContactState flame;
		unsigned int tick = 1000;
		FlameContactResult contact = RegisterFlameContact(flame, tick);
		assert(contact.burst && contact.damage && !contact.ignite && !contact.tyre);
		unsigned int firstFlame = 0, firstTyre = 0, damagePulses = 1, tyrePulses = 0,
			ignitions = 0;
		for (int shot = 1; shot <= 16; shot++) {
			tick += 125;
			contact = RegisterFlameContact(flame, tick);
			assert(!contact.burst);
			if (contact.damage) damagePulses++;
			if (contact.tyre) tyrePulses++;
			if (contact.ignite) { ignitions++; if (!firstFlame) firstFlame = tick; }
			if (contact.tyre && !firstTyre) firstTyre = tick;
		}
		assert(flame.exposureMs == 2000);
		assert(firstFlame == 1500);
		assert(ignitions == 1);
		assert(firstTyre == 1750);
		assert(damagePulses == 9);
		assert(tyrePulses == 6);
		//every later contact keeps the burn alive from that contact
		assert(flame.burning && flame.burnUntilTick == tick + kFlameBurnMs);
		assert(flame.nextChainTick == 1500 + kFlameChainIntervalMs);
	}
	{
		//isolated shots never ignite, each one is its own burst
		FlameContactState flame;
		for (unsigned int tick = 1000; tick <= 5000; tick += 500) {
			FlameContactResult contact = RegisterFlameContact(flame, tick);
			assert(contact.burst && contact.damage && !contact.ignite && !contact.tyre);
		}
		assert(flame.exposureMs == 0 && !flame.burning);
	}
	{
		//a slow stream inside the continuity window still accumulates
		FlameContactState flame;
		unsigned int firstFlame = 0;
		for (unsigned int tick = 1000; tick <= 2500; tick += 300) {
			FlameContactResult contact = RegisterFlameContact(flame, tick);
			if (contact.ignite && !firstFlame) firstFlame = tick;
		}
		assert(firstFlame == 1600);
		//a pause past the window starts the exposure over but the car stays alight
		FlameContactResult contact = RegisterFlameContact(flame, 3000);
		assert(contact.burst && flame.exposureMs == 0 && !contact.ignite);
		assert(flame.burning && flame.burnUntilTick == 2500 + kFlameBurnMs);
	}
	{
		//a healthy car burns out after one burn, taking a quarter of its health
		FlameContactState flame;
		assert(IgniteFlame(flame, 1000));
		assert(!IgniteFlame(flame, 1100) && flame.burnUntilTick == 1100 + kFlameBurnMs);
		float health = 1600.0f;
		unsigned int tick = 1100;
		unsigned int shaderPlays = 0, chains = 0, endedAt = 0;
		float firstShader = 0;
		while (tick < 12000) {
			FlameBurnResult burn = UpdateFlameBurn(flame, tick, 0.05f, health, 1600.0f);
			health -= burn.damage;
			if (burn.shaderSeconds > 0) { shaderPlays++; if (!firstShader) firstShader = burn.shaderSeconds; }
			if (burn.chain) chains++;
			assert(!burn.cookOff);
			if (burn.ended) { endedAt = tick; break; }
			tick += 50;
		}
		assert(endedAt == 1100 + kFlameBurnMs);
		assert(health > 1200.0f && health < 1230.0f);
		assert(firstShader == 8.0f);
		//a second shader would only outlast the burn, so one play covers it
		assert(shaderPlays == 1);
		assert(chains == 8);
		assert(!flame.burning && flame.shaderUntilTick == 0);
	}
	{
		//a damaged car feeds the fire, burns to the cook-off and detonates
		FlameContactState flame;
		IgniteFlame(flame, 1000);
		float health = 700.0f;
		unsigned int tick = 1000, cookOffAt = 0, plateauAt = 0, shaderPlays = 0;
		while (tick < 40000) {
			FlameBurnResult burn = UpdateFlameBurn(flame, tick, 0.05f, health, 1600.0f);
			assert(!burn.ended);
			health -= burn.damage;
			if (burn.shaderSeconds > 0) shaderPlays++;
			if (health <= 1.0f && !plateauAt) plateauAt = tick;
			if (burn.cookOff) { cookOffAt = tick; break; }
			tick += 50;
		}
		assert(plateauAt > 1000 + kFlameBurnMs);
		assert(health == 1.0f);
		assert(cookOffAt == plateauAt + kFlameCookOffMs);
		assert(flame.cookOffTick == plateauAt + kFlameCookOffMs);
		//the shader was refreshed every six seconds of the sustained burn
		assert(shaderPlays >= 3);
		//the wreck path clears the entry, but a zero health tick also ends it
		FlameBurnResult gone = UpdateFlameBurn(flame, cookOffAt + 50, 0.05f, 0, 1600.0f);
		assert(gone.ended && !flame.burning);
	}
	{
		//extinguished state ignores updates, and a fresh ignition resets cook-off
		FlameContactState flame;
		IgniteFlame(flame, 1000);
		flame.cookOffTick = 5000;
		ExtinguishFlame(flame);
		FlameBurnResult idle = UpdateFlameBurn(flame, 1100, 0.05f, 1600.0f, 1600.0f);
		assert(idle.damage == 0 && !idle.ended && !idle.chain && idle.shaderSeconds == 0);
		assert(IgniteFlame(flame, 2000) && flame.cookOffTick == 0);
		//a non finite frame time deals no damage but keeps the state machine moving
		FlameBurnResult nan = UpdateFlameBurn(flame, 2100, std::numeric_limits<float>::quiet_NaN(), 1600.0f, 1600.0f);
		assert(nan.damage == 0 && nan.shaderSeconds > 7.8f && nan.shaderSeconds < 8.0f && !nan.ended);
	}
	{
		//tick wrap at 49.7 days
		FlameContactState flame;
		unsigned int tick = 0xFFFFFF00u;
		FlameContactResult contact;
		unsigned int firstFlame = 0;
		for (int shot = 0; shot <= 8; shot++, tick += 125) {
			contact = RegisterFlameContact(flame, tick);
			if (contact.ignite && !firstFlame) firstFlame = tick;
		}
		assert(firstFlame == 0xFFFFFF00u + 500u);
		assert(flame.burning);
		FlameBurnResult burn = UpdateFlameBurn(flame, tick, 0.05f, 1600.0f, 1600.0f);
		assert(burn.shaderSeconds > 7.8f && burn.shaderSeconds <= 8.0f && burn.damage > 0 && !burn.ended);
		burn = UpdateFlameBurn(flame, flame.burnUntilTick, 0.05f, 1600.0f, 1600.0f);
		assert(burn.ended);
	}
	assert(FlamePulseDamage(500.0f, 20.0f, 16.0f, 1.0f, false) == 10.0f);
	assert(FlamePulseDamage(500.0f, 0.0f, 16.0f, 1.5f, false) == 12.0f);
	assert(FlamePulseDamage(500.0f, 20.0f, 16.0f, 1.0f, true) == 500.0f);
	assert(FlamePulseDamage(500.0f, 20.0f, 16.0f, 0.0f, true) == 500.0f);
	assert(FlamePulseDamage(0.0f, 20.0f, 16.0f, 1.0f, false) == 0.0f);

	using VehicleDamageFx::BlastFalloff;
	using VehicleDamageFx::BlastDamage;
	using VehicleDamageFx::BlastLaunch;
	using VehicleDamageFx::BlastDirection;
	assert(BlastFalloff(0, 768) == 1.0f);
	assert(BlastFalloff(384, 768) == 0.75f);
	assert(BlastFalloff(768, 768) == 0);
	assert(BlastFalloff(900, 768) == 0);
	assert(BlastFalloff(-1, 768) == 0);
	assert(BlastFalloff(10, 0) == 0);
	assert(BlastFalloff(std::numeric_limits<float>::quiet_NaN(), 768) == 0);
	assert(BlastDamage(100, 0.75f, 1.0f) == 75.0f);
	assert(BlastDamage(100, 0, 1.0f) == 0);
	assert(BlastDamage(0, 1, 1.0f) == 0);
	assert(BlastDamage(100, 1, 0) == 0);
	//a frag at 375 force and a missile at 450 both saturate, the car blast at 50 does not
	assert(BlastLaunch(375, 1) == VehicleDamageFx::kBlastLaunchMax);
	assert(BlastLaunch(450, 0.5f) == VehicleDamageFx::kBlastLaunchMax * 0.5f);
	assert(BlastLaunch(50, 1) < VehicleDamageFx::kBlastLaunchMax);
	assert(BlastLaunch(50, 1) > VehicleDamageFx::kBlastLaunchMax * 0.8f);
	assert(BlastLaunch(0, 1) == 0);
	assert(BlastLaunch(375, 0) == 0);
	float dir[3];
	//a grenade on the ground beside a car, the centre sits above it
	assert(BlastDirection(100, 0, 60, 0.7f, dir));
	assert(dir[0] > 0.8f && dir[1] == 0 && dir[2] > 0.5f && dir[2] < 0.6f);
	//level with the centre or above it the lift halves
	assert(BlastDirection(100, 0, 0, 0.7f, dir) && dir[2] > 0.3f && dir[2] < 0.35f);
	assert(BlastDirection(0, 0, 40, 0.7f, dir) && dir[0] == 0 && dir[1] == 0 && dir[2] == 1.0f);
	assert(BlastDirection(0, -100, -30, 0.7f, dir) && dir[1] < -0.9f && dir[2] > 0.3f);
	assert(!BlastDirection(std::numeric_limits<float>::quiet_NaN(), 0, 0, 0.7f, dir));
	assert(!BlastDirection(1, 0, 0, 0.7f, nullptr));
	assert(VehicleDamageFx::BlastCookOffDelay(0xFF002290) >= 1500u
		&& VehicleDamageFx::BlastCookOffDelay(0xFF002290) < 3500u);

	using VehicleDamageFx::FlameBox;
	using VehicleDamageFx::FlameRayHitsBox;
	using VehicleDamageFx::FlamePointInBox;
	FlameBox box = VehicleDamageFx::FlameBoxFromFootprint(120, 90, 70, 30, 140);
	assert(VehicleDamageFx::FlameBoxValid(box));
	assert(box.minX == -140.0f && box.maxX == 170.0f);
	assert(box.minY == -100.0f && box.maxY == 100.0f);
	assert(box.minZ == -10.0f && box.maxZ == 140.0f);
	float entry = -1.0f;
	//head on from 500 units ahead, the flame width at that distance is about 53
	assert(FlameRayHitsBox(box, 500, 0, 40, -1, 0, 0, 640, &entry));
	assert(entry > 270.0f && entry < 285.0f);
	//the width is taken at the ray end when the probe cut it short, 300 reaches, 200 does not
	assert(FlameRayHitsBox(box, 500, 0, 40, -1, 0, 0, 300));
	assert(!FlameRayHitsBox(box, 500, 0, 40, -1, 0, 0, 200));
	//alongside within the flame width hits, two car widths out misses
	assert(FlameRayHitsBox(box, 500, 140, 40, -1, 0, 0, 640));
	assert(!FlameRayHitsBox(box, 500, 300, 40, -1, 0, 0, 640));
	//over the roof misses, under the datum misses
	assert(!FlameRayHitsBox(box, 500, 0, 260, -1, 0, 0, 640));
	assert(!FlameRayHitsBox(box, 500, 0, -120, -1, 0, 0, 640));
	//pointing away misses, starting inside enters at zero
	assert(!FlameRayHitsBox(box, 500, 0, 40, 1, 0, 0, 640));
	assert(FlameRayHitsBox(box, 0, 0, 40, 1, 0, 0, 640, &entry) && entry == 0.0f);
	//a diagonal through the corner
	assert(FlameRayHitsBox(box, 400, 400, 40, -1, -1, 0, 640));
	assert(!FlameRayHitsBox(box, 400, 800, 40, -1, -1, 0, 640));
	assert(!FlameRayHitsBox(box, 500, 0, 40, 0, 0, 0, 640));
	assert(!FlameRayHitsBox(box, 500, 0, 40, -1, 0, 0, 0));
	assert(!FlameRayHitsBox(box, std::numeric_limits<float>::quiet_NaN(), 0, 40,
		-1, 0, 0, 640));
	assert(FlamePointInBox(box, 200, 0, 40, 48));
	assert(!FlamePointInBox(box, 230, 0, 40, 48));
	assert(FlamePointInBox(box, 0, -140, 40, 48));
	assert(!FlamePointInBox(box, 0, -160, 40, 48));
	assert(!FlamePointInBox(box, 0, 0, 40, -1));
	FlameBox bad;
	assert(!VehicleDamageFx::FlameBoxValid(bad));
	assert(!FlameRayHitsBox(bad, 500, 0, 40, -1, 0, 0, 640));
	assert(!FlamePointInBox(bad, 0, 0, 0, 48));

	using VehicleDamageFx::SmokeStage;
	using VehicleDamageFx::ProjectileDamage;
	assert(SmokeStage(true, 1.0f) == 0);
	assert(SmokeStage(true, 0.5001f) == 0);
	assert(SmokeStage(true, 0.5f) == 1);
	assert(SmokeStage(true, 0.2501f) == 1);
	assert(SmokeStage(true, 0.25f) == 2);
	assert(SmokeStage(true, 0.0f) == 2);
	assert(SmokeStage(false, 0.0f) == 0);
	assert(ProjectileDamage(500.0f, 20.0f, 1.5f, false) == 30.0f);
	assert(ProjectileDamage(500.0f, 1.0f, 1.0f, true) == 500.0f);
	assert(ProjectileDamage(500.0f, 0.0f, 1.0f, true) == 0.0f);

	using VehicleDamageFx::EngineImpactStrength;
	using VehicleDamageFx::ExposedEngineSmokeState;
	using VehicleDamageFx::TriggerExposedEngineImpact;
	assert(EngineImpactStrength(10.0f) == 0);
	assert(EngineImpactStrength(10.01f) >= 0.25f);
	assert(EngineImpactStrength(25.0f) == 1.0f);
	assert(EngineImpactStrength(80.0f) == 1.0f);
	assert(EngineImpactStrength(std::numeric_limits<float>::quiet_NaN()) == 0);
	assert(VehicleDamageFx::ExposedEngineHit(0, 0, 0));
	assert(VehicleDamageFx::ExposedEngineHit(70.0f, -50.0f, 65.0f));
	assert(!VehicleDamageFx::ExposedEngineHit(0, 73.0f, 0));
	assert(!VehicleDamageFx::ExposedEngineHit(90.0f, 0, 0));
	assert(!VehicleDamageFx::ExposedEngineHit(
		std::numeric_limits<float>::quiet_NaN(), 0, 0));

	ExposedEngineSmokeState healthy;
	assert(Tick(healthy, true, true, 0.8f, 1.0f) == 0);
	ExposedEngineSmokeState parkedDamaged;
	assert(Tick(parkedDamaged, true, false, 0.2f, 1.0f) == 0);

	ExposedEngineSmokeState damaged;
	float damagedStart = Tick(damaged, true, true, 0.4f, 0.1f);
	assert(damagedStart > 0 && damagedStart < 0.38f);
	float lightWisp = Tick(damaged, true, true, 0.4f, 0.5f);
	assert(lightWisp > damagedStart);
	float lightGap = Tick(damaged, true, true, 0.4f, 1.2f);
	assert(lightGap < lightWisp);

	ExposedEngineSmokeState critical;
	float heavy = Tick(critical, true, true, 0.2f, 1.0f);
	assert(heavy > lightWisp);
	assert(Tick(critical, true, true, 0.2f, 2.0f) > 0.5f);
	float shutdownTail = Tick(critical, true, false, 0.2f, 0.5f);
	assert(shutdownTail > 0.2f);
	assert(Tick(critical, true, false, 0.2f, 1.5f) > 0);
	assert(Tick(critical, true, false, 0.2f, 1.0f) == 0);

	ExposedEngineSmokeState parked;
	TriggerExposedEngineImpact(parked, 0.6f);
	assert(Tick(parked, true, false, 1.0f, 0.1f) > 0.5f);
	assert(Tick(parked, true, false, 1.0f, 4.0f) == 0);
	TriggerExposedEngineImpact(parked, 1.0f);
	assert(Tick(parked, false, false, 1.0f, 0.05f) == 0);
	assert(parked.impact == 0 && parked.scale == 0);
	std::puts("vehicle damage fx passed");
}
