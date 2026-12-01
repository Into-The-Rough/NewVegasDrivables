#include "dynamics/LeaderMotion.h"
#include <cassert>
#include <cstdio>
#include <limits>

static void Near(float actual, float expected, float tolerance = 0.02f)
{
	assert(std::isfinite(actual) && std::fabs(actual - expected) < tolerance);
}

int main()
{
	constexpr unsigned leader = 0x41000200;
	constexpr float dt = 1.0f / 60.0f;
	LeaderMotion::State state;
	auto target = LeaderMotion::Sample(state, leader, 100, 500, 0, 80, 220, dt);
	assert(!target.valid);
	Near(target.velX, 0);
	float y = 500, lastSpeed = 0;
	for (int frame = 0; frame < 120; ++frame) {
		y += 140 * dt;
		target = LeaderMotion::Sample(state, leader, 100, y, 0, 80, 220, dt);
		assert(target.valid && target.velY >= lastSpeed - 0.01f && target.velY <= 140.01f);
		Near(target.x, 180);
		Near(target.y, y - 220);
		Near(target.velX, 0);
		lastSpeed = target.velY;
	}
	Near(target.velY, 140);
	FormationFollow::State formation;
	FormationFollow::Tuning tuning;
	FormationFollow::Feelers clear;
	auto command = FormationFollow::Step(formation, target.x, target.y, 0, 2, 8,
		target, clear, tuning, dt);
	Near(command.throttle, 0);
	Near(command.brake, 0);
	for (int frame = 0; frame < 90; ++frame) {
		target = LeaderMotion::Sample(state, leader, 100, y, 0, 80, 220, dt);
		assert(target.valid && target.velY <= lastSpeed && target.velY >= 0);
		lastSpeed = target.velY;
	}
	Near(target.velY, 0);
	command = FormationFollow::Step(formation, target.x, target.y, 0, 2, 8,
		target, clear, tuning, dt);
	assert(command.brake > 0 && command.throttle == 0);

	target = LeaderMotion::Sample(state, leader, 100, y + 5000, 0, 0, 220, dt);
	assert(!target.valid && target.velX == 0 && target.velY == 0);
	target = LeaderMotion::Sample(state, leader, 100, y + 5000, 0, 0, 220, dt);
	assert(target.valid && target.velY == 0);
	target = LeaderMotion::Sample(state, leader + 1, 100, y + 5001, 0, 0, 220, dt);
	assert(!target.valid && target.velY == 0);

	const float bad[] = {0, -dt, 0.21f, std::numeric_limits<float>::infinity(),
		std::numeric_limits<float>::quiet_NaN()};
	for (float value : bad) {
		target = LeaderMotion::Sample(state, leader, 100, 100, 0, 0, 220, value);
		assert(!target.valid && !state.id && state.velX == 0 && state.velY == 0);
	}
	for (int field = 0; field < 5; ++field) {
		float values[] = {100, 100, 0, 80, 220};
		values[field] = std::numeric_limits<float>::quiet_NaN();
		target = LeaderMotion::Sample(state, leader, values[0], values[1], values[2],
			values[3], values[4], dt);
		assert(!target.valid && !state.id);
	}
	target = LeaderMotion::Sample(state, 0, 0, 0, 0, 0, 220, dt);
	assert(!target.valid && !state.id);
	LeaderMotion::Sample(state, leader, 500, 600, 1.57079633f, 80, 220, dt);
	target = LeaderMotion::Sample(state, leader, 500, 600, 1.57079633f, 80, 220, dt);
	assert(target.valid);
	Near(target.x, 280);
	Near(target.y, 520);
	std::puts("PASS leader motion: moving/stopped NPC pace, formation braking, offsets and discontinuities");
}
