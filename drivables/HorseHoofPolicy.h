#pragma once
#include <cmath>

namespace HorseHoofPolicy
{
	struct Window { float liftStart, liftEnd, plantStart, plantEnd; };
	struct Profile { const char* name; const char* sequence; const char* file; float duration; bool loop; Window feet[4]; };
	inline bool Within(float phase, float begin, float end)
	{
		return begin != end && (begin < end ? phase >= begin && phase <= end : phase >= begin || phase <= end);
	}
	struct Foot
	{
		bool armed = false, planting = false;
		float cooldown = 0, low = 0, high = 0;
		bool lifting = false;
		bool Step(float lift, float plant, float dt, float relativeHeight)
		{
			cooldown = cooldown > dt ? cooldown - dt : 0;
			if (lift >= .6f && plant < .4f && !cooldown) {
				if (!lifting) { low = high = relativeHeight; lifting = true; }
				low = std::fmin(low, relativeHeight); high = std::fmax(high, relativeHeight);
				if (high - low >= .5f) armed = true;
				planting = false;
			}
			else lifting = false;
			if (armed && plant >= .6f) { armed = false; planting = true; }
			if (plant < .4f) planting = false;
			return planting;
		}
		void Consume() { armed = planting = false; cooldown = .15f; }
	};
	inline bool ClockAdvance(float before, float after, float duration, bool loop, float expected)
	{
		if (!std::isfinite(before) || !std::isfinite(after) || !std::isfinite(duration)
			|| !std::isfinite(expected) || duration <= 0 || expected <= 0 || expected > duration * .3f) return false;
		float delta = after - before;
		if (loop && delta < -duration * .5f) delta += duration;
		return delta >= 0 && delta <= expected * 2.5f + .005f;
	}
}
