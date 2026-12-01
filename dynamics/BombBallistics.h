#pragma once
#include <cmath>

//a gravity round flies the engine's parabola: launch velocity plus a constant fall
//(0x9a6e90 steps the same arc for ai lobbing). game units, gravity positive
namespace BombBallistics
{
	struct Vec { float x = 0, y = 0, z = 0; };
	struct Launch { Vec origin, velocity; float gravity = 0; };

	inline Vec At(const Launch& l, float t)
	{
		return { l.origin.x + l.velocity.x * t, l.origin.y + l.velocity.y * t,
			l.origin.z + l.velocity.z * t - 0.5f * l.gravity * t * t };
	}

	inline float Length(const Vec& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

	//the bay pushes the round clear downward on top of the airframe's own motion
	inline Vec ReleaseVelocity(const Vec& aircraft, float eject)
	{
		return { aircraft.x, aircraft.y, aircraft.z - eject };
	}

	//seconds until the arc falls to groundZ, negative when it never does
	inline float FallTime(const Launch& l, float groundZ)
	{
		float a = 0.5f * l.gravity, b = -l.velocity.z, c = groundZ - l.origin.z;
		if (a <= 0) return b > 0 && c < 0 ? -c / b : -1;
		float d = b * b - 4 * a * c;
		if (d < 0) return -1;
		float t = (-b + std::sqrt(d)) / (2 * a);
		return t > 0 ? t : -1;
	}

	//arc segments sized so the walk covers the expected fall with margin
	inline float SegmentSeconds(float expectedFall, unsigned segments, float maximum)
	{
		float horizon = expectedFall > 0 ? expectedFall * 1.6f + 1.0f : maximum;
		if (horizon > maximum) horizon = maximum;
		return horizon / (float)segments;
	}
}
