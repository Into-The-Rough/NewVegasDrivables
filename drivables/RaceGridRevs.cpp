#include "RaceGridRevs.h"
#include "Log.h"
#include <cmath>

namespace Drivables::RaceGridRevs {
	static float s_clock = 0;
	static float s_timeToGo = kUnknownTimeToGo;
	static bool s_running = false;
	static UInt32 s_salt = 0;

	static UInt32 Mix(UInt32 x)
	{
		x ^= x >> 16;
		x *= 0x7FEB352Du;
		x ^= x >> 15;
		x *= 0x846CA68Bu;
		x ^= x >> 16;
		return x;
	}

	static float Unit(UInt32 seed, UInt32 cell, UInt32 field)
	{
		return (Mix(seed ^ Mix(cell * 0x9E3779B9u + field)) >> 8) * (1.0f / 16777216.0f);
	}

	static float Clamp01(float value)
	{
		return value < 0 ? 0 : value > 1 ? 1
										 : value;
	}

	static float Blip(UInt32 seed, float clock, const Mood& mood)
	{
		float shifted = clock + Unit(seed, 0xFFFFFFFFu, 0) * mood.cell;
		float slot = std::floor(shifted / mood.cell);
		UInt32 cell = (UInt32)slot;
		if (Unit(seed, cell, 1) >= mood.chance) return 0;
		float tap = mood.tapMin + (mood.tapMax - mood.tapMin) * Unit(seed, cell, 2);
		float start = (mood.cell - tap - kReleaseSeconds) * Unit(seed, cell, 3);
		float t = shifted - slot * mood.cell - start;
		if (t < 0 || t >= tap + kReleaseSeconds) return 0;
		float shape = t < kAttackSeconds ? t / kAttackSeconds : t < tap ? 1
																		: 1 - (t - tap) / kReleaseSeconds;
		return Clamp01(shape) * (mood.depthMin + (mood.depthMax - mood.depthMin) * Unit(seed, cell, 4));
	}

	float Pattern(UInt32 seed, float clock, float timeToGo)
	{
		if (!(timeToGo > 0) || !(clock >= 0) || !std::isfinite(clock)) return 0;
		float urgency = Clamp01((kUrgentSeconds - timeToGo) / kUrgentSeconds);
		float calm = Blip(seed, clock, kCalm) * (1 - urgency);
		if (urgency <= 0) return calm;
		float urgent = Blip(Mix(seed ^ 0x5BD1E995u), clock, kUrgent);
		urgent = (urgent > kUrgentFloor ? urgent : kUrgentFloor) * urgency;
		return calm > urgent ? calm : urgent;
	}

	void Reset()
	{
		s_running = false;
		s_clock = 0;
		s_timeToGo = kUnknownTimeToGo;
	}

	void Advance(float dt, bool grid, float timeToGo)
	{
		if (!grid || !(timeToGo > 0)) {
			if (s_running) Log("race grid revs: end after %.2f s", s_clock);
			Reset();
			return;
		}
		if (!s_running) {
			s_running = true;
			s_clock = 0;
			++s_salt;
			Log("race grid revs: start, salt %u", s_salt);
		}
		if (std::isfinite(dt) && dt > 0) s_clock += dt;
		s_timeToGo = timeToGo;
	}

	bool Running()
	{
		return s_running;
	}

	float Throttle(UInt32 slot)
	{
		return s_running ? Pattern(Mix(slot + 1) ^ Mix(s_salt), s_clock, s_timeToGo) : 0;
	}
}
