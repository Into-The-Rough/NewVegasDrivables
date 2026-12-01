#pragma once

#include <cmath>

namespace RepulsorPolicy
{
	constexpr unsigned kMaxActors = 256;
	constexpr unsigned kMaxRays = 24;
	constexpr unsigned kMaxPushes = 24;
	constexpr float kFlashSeconds = 0.6f;
	constexpr float kCoreFraction = 0.35f;
	constexpr float kEdgeForce = 0.4f;
	constexpr float kHubLift = 40.0f;
	constexpr float kRayStandoff = 60.0f;
	constexpr float kTorsoLift = 50.0f;
	constexpr float kOriginDrop = 20.0f;

	inline float Clamped(float value, float low, float high, float fallback)
	{
		return std::isfinite(value) ? (value < low ? low : value > high ? high : value) : fallback;
	}
	inline float Radius(float value) { return Clamped(value, 0, 3000, 600); }
	inline float BaseForce(float value) { return Clamped(value, 0, 100, 14); }
	inline float Cooldown(float value) { return Clamped(value, 0, 60, 4); }

	//full strength inside the core, easing to the edge share at the rim
	inline float ForceAt(float distance, float radius, float base)
	{
		if (!std::isfinite(distance) || distance < 0 || radius <= 0 || distance > radius) return 0;
		float core = radius * kCoreFraction;
		if (distance <= core) return base;
		float t = (distance - core) / (radius - core);
		return base * (1 - t * (1 - kEdgeForce));
	}

	inline float FlashAt(float seconds)
	{
		if (!std::isfinite(seconds) || seconds < 0 || seconds >= kFlashSeconds) return 0;
		return 1 - seconds / kFlashSeconds;
	}

	inline bool Ready(bool fired, float sinceFire, float cooldown)
	{
		return !fired || !std::isfinite(sinceFire) || sinceFire < 0 || sinceFire >= Cooldown(cooldown);
	}
}
