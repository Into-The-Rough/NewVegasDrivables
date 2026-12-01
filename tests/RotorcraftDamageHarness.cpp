#include "../dynamics/RotorcraftDamage.h"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace RotorcraftDamage;

static Input Air(float speed = 0)
{
	Input in;
	in.valid = in.support = in.gearDown = true;
	in.hull = 1; in.generation = 1; in.world = 1;
	in.gap = 100; in.restGap = 32;
	in.inwardSpeed = speed; in.verticalSpeed = -speed;
	return in;
}

static Contact Land(State& state, float speed, bool gear, int fps)
{
	Input in = Air(speed);
	in.gearDown = gear;
	for (int i = 0; i < fps / 2; i++) Update(state, in, 1.0f / fps);
	in.gap = gear ? 32 : 0;
	in.inwardSpeed = in.verticalSpeed = 0;
	Contact event;
	int count = 0;
	for (int i = 0; i < fps; i++) {
		Contact c = Update(state, in, 1.0f / fps);
		if (c.touchdown) { event = c; count++; }
	}
	assert(count == 1);
	return event;
}

int main()
{
	const int rates[] = { 30, 60, 120 };
	for (int fps : rates) {
		State soft, hard, belly;
		assert(Land(soft, 1.5f, true, fps).damageFraction == 0);
		Contact hit = Land(hard, 7, true, fps);
		assert(hit.damageFraction > 0.2f && hit.damageFraction < 0.3f);
		assert(Land(belly, 7, false, fps).damageFraction > hit.damageFraction);
		assert(Land(hard, 5, true, fps).touchdown);
	}
	State stopped;
	Input in = Air(); in.gap = 32;
	for (int i = 0; i < 120; i++) assert(!Update(stopped, in, 1.0f / 60).touchdown);
	assert(!stopped.armed);
	State drop;
	in = Air(9);
	for (int i = 0; i < 30; i++) Update(drop, in, 1.0f / 60);
	in.gap = 0; in.inwardSpeed = 0; in.verticalSpeed = 4.0f;
	Contact bounce = Update(drop, in, 1.0f / 60);
	assert(bounce.touchdown && bounce.damageFraction > 0.3f);
	assert(!Update(drop, in, 1.0f / 60).touchdown);
	State skim;
	in = Air(8);
	for (int i = 0; i < 30; i++) Update(skim, in, 1.0f / 60);
	in.gap = 32;
	assert(!Update(skim, in, 1.0f / 60).touchdown);
	in.support = false;
	for (int i = 0; i < 30; i++) assert(!Update(skim, in, 1.0f / 60).touchdown);
	State teleport;
	in = Air(20);
	for (int i = 0; i < 30; i++) Update(teleport, in, 1.0f / 60);
	in.gap = 32; in.z = 10000; in.inwardSpeed = in.verticalSpeed = 0;
	for (int i = 0; i < 30; i++) assert(!Update(teleport, in, 1.0f / 60).touchdown);
	State changed;
	in = Air(20);
	for (int i = 0; i < 30; i++) Update(changed, in, 1.0f / 60);
	in.world++; in.gap = 32;
	for (int i = 0; i < 30; i++) assert(!Update(changed, in, 1.0f / 60).touchdown);
	in.valid = false;
	assert(!Update(changed, in, 0.016f).touchdown && !changed.initialized);
	in.valid = true; in.gap = std::numeric_limits<float>::quiet_NaN();
	assert(!Update(changed, in, 0.016f).touchdown && !changed.initialized);
	float scrapeDamage[2] = {};
	for (int k = 0; k < 2; k++) {
		int fps = k ? 120 : 30;
		State sliding;
		in = Air(); in.gearDown = false; in.gap = 0; in.planarSpeed = 10;
		Update(sliding, in, 1.0f / fps);
		for (int i = 0; i < fps * 3; i++) {
			Contact c = Update(sliding, in, 1.0f / fps);
			assert(c.scrape > 0 && !c.touchdown);
			scrapeDamage[k] += c.damageFraction;
		}
		in.gearDown = true; in.gap = 32;
		assert(Update(sliding, in, 1.0f / fps).scrape == 0);
	}
	assert(std::fabs(scrapeDamage[0] - scrapeDamage[1]) < 0.0001f);
	Performance healthy = Evaluate(1, 0, 1, true, 1);
	Performance worn = Evaluate(0.35f, 0, 1, true, 1);
	Performance critical = Evaluate(0.1f, 0, 1, true, 1);
	assert(healthy.lift == 1 && healthy.yaw == 0 && healthy.vibration == 0);
	assert(worn.lift < healthy.lift && critical.lift < worn.lift);
	assert(critical.lift * (9.8f + 12.0f) < 9.8f);
	assert(worn.yaw < 0 && std::fabs(critical.yaw) <= 0.10f);
	assert(Evaluate(0.1f, 0, 1, true, 2).yaw > 0);
	assert(Evaluate(0.1f, 0, 1, false, 1).yaw == 0);
	assert(Evaluate(0.1f, 0, 0, true, 1).yaw == 0);
	assert(Evaluate(1, 12, 1, true, 1).lift == 1);
	assert(Evaluate(0.1f, 0, 1, true, 1).lift != Evaluate(0.1f, 0.7f, 1, true, 1).lift);
	std::puts("rotorcraft damage passed");
}
