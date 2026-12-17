#include "../drivables/HorseMotionPolicy.h"
#include "../drivables/HorseMotion.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <initializer_list>

static void Check(const HorseMotionPolicy::Weights& weights)
{
	assert(weights.straight >= 0 && weights.left >= 0 && weights.right >= 0);
	assert(std::fabs(weights.straight + weights.left + weights.right - 1) < .000001f);
	assert(weights.left == 0 || weights.right == 0);
}

int main()
{
	for (float level : {.01f, .1f, .5f, 1.0f}) {
		float clock = 100, start = clock - .12f * (1 - level), end = clock + .12f * level;
		float before = (end - clock) / (end - start);
		assert(HorseMotionPolicy::ExtendFade(clock, .75f, start, end));
		assert(std::fabs((end - clock) / (end - start) - before) < .0001f);
		assert(std::fabs(end - clock - .75f) < .0001f);
		assert(!HorseMotionPolicy::ExtendFade(clock, .75f, start, end));
		assert(!HorseMotionPolicy::ExtendFade(clock, 0, start, end));
		assert(!HorseMotionPolicy::ExtendFade(clock, NAN, start, end));
	}
	//0xa37260 uses only the highest two priorities and applies highest ease twice
	auto pivotWeight = [](float t, float release) {
		float bridge = std::fmax(0.0f, 1 - t / release);
		float pivot = std::fmin(1.0f, t / (2.0f / 3));
		float walking = std::fmax(0.0f, 1 - t / .2f);
		float idle = std::fmax(0.0f, 1 - t / (2.0f / 3));
		if (bridge > 0) return pivot * (1 - bridge) / (bridge * bridge + pivot * (1 - bridge));
		float lower = walking > 0 ? walking : idle;
		return pivot * pivot / (pivot * pivot + lower * (1 - pivot));
	};
	assert(pivotWeight(.12f - .000001f, .12f) - pivotWeight(.12f, .12f) > .9f);
	float release = 2.0f / 3 + .12f;
	for (float boundary : {.12f, .2f, 2.0f / 3, release})
		assert(std::fabs(pivotWeight(boundary - .000001f, release) - pivotWeight(boundary, release)) < .0001f);
	float endpoints[4] = {};
	unsigned index = 0;
	for (unsigned fps : {20u, 30u, 60u, 144u}) {
		HorseMotionPolicy::Curve curve;
		float dt = 1.0f / fps;
		for (float target : {.25f, .3f, .65f, 1.f, -1.f, 0.f}) {
			bool crossed = false;
			for (unsigned frame = 0; frame < fps * 3; ++frame) {
				float previous = curve.value;
				Check(curve.Step(target, 1, .3f, dt));
				assert(std::fabs(curve.value - previous) <= HorseMotionPolicy::kMaxBendSpeed * dt + .000001f);
				assert(std::fabs(curve.velocity) <= HorseMotionPolicy::kMaxBendSpeed);
				if (target == 1 && frame < fps / 4) assert(curve.value < .90f);
				if (target == -1 && previous >= 0 && curve.value <= 0) crossed = true;
				if (target == 1 && frame == fps / 2 - 1) endpoints[index] = curve.value;
			}
			float expected = target == .65f ? std::pow(.5f, 1.35f) : std::fabs(target) <= .3f ? 0
																							  : target;
			assert(std::fabs(curve.value - expected) < .00001f);
			if (target == -1) assert(crossed);
		}
		++index;
	}
	for (float end : endpoints) assert(std::fabs(end - endpoints[3]) < .01f);
	HorseMotionPolicy::Curve curve;
	curve.Step(1, 1, 0, .05f);
	float held = curve.value;
	curve.Step(-1, 1, 0, 0);
	curve.Step(-1, 1, 0, -.01f);
	curve.Step(std::numeric_limits<float>::quiet_NaN(), 1, 0, .01f);
	curve.Step(1, 0, 0, .01f);
	assert(curve.value == held);
	for (unsigned i = 0; i < 10000; ++i) {
		float previous = curve.value;
		Check(curve.Step(std::sin(i * .037f) * 2, .25f + std::fabs(std::sin(i * .011f)), .3f, 1.f / 60));
		assert(std::fabs(curve.value - previous) <= HorseMotionPolicy::kMaxBendSpeed / 60 + .000001f);
	}
	float previous = curve.value;
	Check(curve.Step(-1, 1, 0, 10));
	assert(std::fabs(curve.value - previous) <= HorseMotionPolicy::kMaxBendSpeed * 0.1f + .000001f);
	for (unsigned group = 0; group < 256; ++group) {
		unsigned gait = HorseMotion::GaitForGroup(group);
		unsigned straight = HorseMotion::StraightGroup(group);
		assert(HorseMotion::GaitForGroup(straight) == gait);
		if (gait == HorseMotion::GaitCount) assert(straight == group);
	}
	std::puts("horse bend: progressive amount, bounded speed, smooth reversal, hitch and pause safety, all gait routing passed");
}
