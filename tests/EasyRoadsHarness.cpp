#include "../dynamics/EasyRoads.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

using namespace EasyRoads;

static bool Near(float a, float b) { return std::fabs(a - b) < 1.0e-4f; }

int main()
{
	float result = 0;
	Lift landing;
	landing.reference = -10;
	assert(!Limit(landing, 0, 1.5f, result) && landing.gained == 0 && landing.trimmed == 0);
	Lift bounce;
	bounce.reference = -10;
	assert(Limit(bounce, 4, 1.5f, result) && Near(result, 1.5f) && Near(bounce.trimmed, 2.5f));

	Lift strike;
	assert(Limit(strike, 8, 1.5f, result) && Near(result, 1.5f));
	strike.reference = 1.5f;
	assert(Limit(strike, 6, 1.5f, result) && Near(result, 1.5f) && Near(strike.trimmed, 11));
	strike.reference = 1.5f;
	assert(!Limit(strike, 1.3f, 1.5f, result) && Near(strike.gained, 1.3f));

	Lift climb;
	climb.reference = 5;
	assert(Limit(climb, 9, 1.5f, result) && Near(result, 6.5f));
	Lift gentle;
	assert(!Limit(gentle, 1, 1.5f, result) && Near(gentle.gained, 1));

	Lift narrowed;
	narrowed.gained = 1.5f;
	narrowed.reference = 2;
	assert(Limit(narrowed, 2.1f, 1, result) && Near(result, 2));
	narrowed.reference = 2;
	assert(!Limit(narrowed, 1.5f, 1, result));

	Lift off;
	assert(!Limit(off, 8, 0, result) && off.gained == 0);
	assert(!Limit(off, std::numeric_limits<float>::quiet_NaN(), 1.5f, result));
	off.reference = std::numeric_limits<float>::infinity();
	assert(!Limit(off, 8, 1.5f, result));

	float ground[3] = {0, 0, 1}, held[3];
	float flat[3] = {0, 0, 1}, pitching[3] = {0, 3, 0.7f};
	assert(!Lean(ground, flat, pitching, 1, held));

	auto leaned = [](float angle, float up[3]) {
		up[0] = std::sin(angle);
		up[1] = 0;
		up[2] = std::cos(angle);
	};
	float up[3];
	leaned(0.30f, up);
	float slow[3] = {0, 1.2f, 0.7f};
	assert(!Lean(ground, up, slow, 1, held));
	float fast[3] = {0.4f, 3, 0.7f};
	assert(Lean(ground, up, fast, 1, held));
	assert(Near(held[1], (kLeanLimit - 0.30f) * kLeanApproach) && held[0] == fast[0] && held[2] == fast[2]);

	leaned(kLeanLimit + 0.2f, up);
	assert(Lean(ground, up, fast, 1, held) && Near(held[1], 0) && held[0] == fast[0] && held[2] == fast[2]);
	float returning[3] = {0.4f, -3, 0.7f};
	assert(!Lean(ground, up, returning, 1, held));
	assert(!Lean(ground, up, fast, 0, held));
	assert(!Lean(ground, up, fast, 0.5f, held) || held[1] > 0);

	float slope[3] = {0, 0.6f, 0.8f}, onSlope[3] = {0, 0.6f, 0.8f};
	assert(!Lean(slope, onSlope, fast, 1, held));
	float bad[3] = {std::numeric_limits<float>::quiet_NaN(), 0, 0};
	leaned(kLeanLimit, up);
	assert(!Lean(ground, up, bad, 1, held));

	{
		//a bike rolled 0.4 rad on level ground: whatever roll rate the solver left becomes the return rate
		const float flat[3] = {0, 0, 1}, forward[3] = {1, 0, 0};
		for (float roll : {0.4f, -0.4f, 0.05f})
			for (float push : {-3.0f, 0.0f, 3.0f}) {
				float c = std::cos(roll), s = std::sin(roll);
				float left[3] = {0, c, s}, up[3] = {0, -s, c}, spin[3] = {push, 0.3f, -0.2f}, out[3];
				assert(Upright(flat, forward, left, up, spin, 1, out));
				assert(std::fabs(out[0] + kRollReturn * roll) < 1e-5f && out[1] == spin[1] && out[2] == spin[2]);
				//turning at the new rate lifts the hull's up back toward the ground's
				assert(out[0] * up[1] > 0);
				assert(Upright(flat, forward, left, up, spin, 0.5f, out) && std::fabs(out[0] - (push + (-kRollReturn * roll - push) * 0.5f)) < 1e-5f);
				assert(!Upright(flat, forward, left, up, spin, 0, out));
			}
		//already over, nose pointed at the sky, or spinning like a crash: left to physics
		float c = std::cos(1.0f), s = std::sin(1.0f);
		float left[3] = {0, c, s}, up[3] = {0, -s, c}, still[3] = {}, out[3];
		assert(c < kTippedUp && !Upright(flat, forward, left, up, still, 1, out));
		const float nose[3] = {0.6f, 0, 0.8f}, level[3] = {0, 1, 0}, top[3] = {-0.8f, 0, 0.6f};
		assert(!Upright(flat, nose, level, top, still, 1, out));
		const float flatLeft[3] = {0, 1, 0}, crash[3] = {kCrashSpin + 0.5f, 0, 0};
		assert(!Upright(flat, forward, flatLeft, flat, crash, 1, out));
	}

	assert(kRiderThrow > 0 && kRiderThrow < 1);
	assert(SupportFrameCore::LevelBlend(1) == 1 && SupportFrameCore::LevelBlend(0.90f) == 0);
	assert(SupportFrameCore::LevelBlend(0.935f) > 0.4f && SupportFrameCore::LevelBlend(0.935f) < 0.6f);
	assert(SupportFrameCore::LevelBlend(std::numeric_limits<float>::quiet_NaN()) == 0);

	std::puts("EasyRoadsHarness passed");
	return 0;
}
