#pragma once

#include <cmath>

namespace RotorWash
{
	constexpr float kReach = 1400;
	constexpr float kFullHeight = 600;
	constexpr float kSampleSeconds = 0.1f;
	constexpr float kMaxSampleTravel = 256;
	constexpr float kDustBirths = 32;
	constexpr float kSprayBirths = 48;
	constexpr unsigned kMaxBirds = 4;

	enum Surface { kNone, kDust, kWater };

	inline float Unit(float value)
	{
		return !std::isfinite(value) || value <= 0 ? 0 : value < 1 ? value : 1;
	}

	inline Surface Select(float hubZ, bool ground, float groundZ,
		bool water, float waterZ, float& surfaceZ)
	{
		surfaceZ = 0;
		if (!std::isfinite(hubZ)) return kNone;
		ground = ground && std::isfinite(groundZ) && groundZ <= hubZ;
		water = water && std::isfinite(waterZ) && waterZ <= hubZ;
		if (water && (!ground || waterZ > groundZ + 2)) {
			surfaceZ = waterZ;
			return hubZ - waterZ < kReach ? kWater : kNone;
		}
		if (ground) {
			surfaceZ = groundZ;
			return hubZ - groundZ < kReach ? kDust : kNone;
		}
		return kNone;
	}

	inline float Strength(float speed, float clearance, float down)
	{
		if (!std::isfinite(clearance) || clearance < 0 || clearance >= kReach) return 0;
		float height = Unit((kReach - clearance) / (kReach - kFullHeight));
		height = height * height * (3 - 2 * height);
		return Unit(speed) * Unit(speed) * height * Unit(down);
	}

	inline float Approach(float current, float target, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return Unit(current);
		float value = Unit(current) + (Unit(target) - Unit(current)) * (1 - std::exp(-dt / 0.15f));
		return value < 0.001f ? 0 : value;
	}
}
