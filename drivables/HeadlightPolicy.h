#pragma once

#include <cmath>

namespace Drivables
{
	namespace HeadlightPolicy
	{
		inline bool AllBroken(unsigned dead, bool single)
		{
			unsigned lamps = single ? 1u : 3u;
			return (dead & lamps) == lamps;
		}

		inline float NormalizeHour(float hour)
		{
			if (!std::isfinite(hour)) return 12.0f;
			hour = fmodf(hour, 24.0f);
			return hour < 0 ? hour + 24.0f : hour;
		}

		inline bool IsDark(bool interior, float hour, float sunriseEnd, float sunsetBegin)
		{
			if (interior) return true;
			if (!std::isfinite(sunriseEnd) || sunriseEnd < 0 || sunriseEnd > 12)
				sunriseEnd = 6.5f;
			if (!std::isfinite(sunsetBegin) || sunsetBegin < 12 || sunsetBegin >= 24)
				sunsetBegin = 18.0f;
			hour = NormalizeHour(hour);
			return hour < sunriseEnd || hour >= sunsetBegin;
		}

		inline float MountForward(float frontDistance)
		{
			if (!std::isfinite(frontDistance) || frontDistance < 50) frontDistance = 100;
			return frontDistance + 20.0f;
		}

		inline float MountHeight(float cgHeight)
		{
			if (!std::isfinite(cgHeight)) cgHeight = 42;
			float height = cgHeight + 25.0f;
			if (height < 55) height = 55;
			else if (height > 95) height = 95;
			return height;
		}

		//the beam pool is a second light thrown down the road, the source light
		//shrinks so the lamp stops reading as an omni glow around the car.
		//radii are absolute, the DrvHeadlight form ships a 1024 pip-boy sphere
		constexpr float kBeamRange = 560.0f;
		constexpr float kBeamTilt = 0.10f;
		constexpr float kBeamLift = 15.0f;
		constexpr float kSourceRadius = 130.0f;
		constexpr float kBeamRadius = 400.0f;
		constexpr float kBeamFadeScale = 1.25f;

		inline float BeamSwing(float steerDeg)
		{
			if (!std::isfinite(steerDeg)) return 0;
			float swing = steerDeg * 0.0174533f * 0.35f;
			if (swing > 0.24f) swing = 0.24f;
			else if (swing < -0.24f) swing = -0.24f;
			return swing;
		}

		//npc rides whose lamps light the ground, nearest the player first, the rest only glow
		constexpr unsigned kNpcCastingRides = 4;

		//distance2 of each lit npc ride, a negative distance is unlit, ties go to the lower slot
		inline bool NpcCasts(const float* distance2, unsigned count, unsigned self)
		{
			if (self >= count || !(distance2[self] >= 0)) return false;
			unsigned nearer = 0;
			for (unsigned i = 0; i < count; ++i)
				if (i != self && distance2[i] >= 0 && (distance2[i] < distance2[self] || (distance2[i] == distance2[self] && i < self)))
					++nearer;
			return nearer < kNpcCastingRides;
		}

		inline float BeamDistance(float hitFraction)
		{
			float distance = hitFraction > 0 && hitFraction <= 1.0f
				? kBeamRange * hitFraction - 30.0f : kBeamRange - 30.0f;
			return distance < 120.0f ? 120.0f : distance;
		}
	}
}
