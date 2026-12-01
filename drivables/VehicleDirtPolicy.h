#pragma once
#include <cmath>
#include <cstdint>

namespace Drivables::VehicleDirtPolicy
{
	//dusty ground from clean to full dust, twice a horse coat's distance
	constexpr float kDirtyDistance = 180000;
	constexpr float kRainWashSeconds = 180;
	//dust under this is too faint to show or to wash
	constexpr float kVisible = .02f;
	//a frame's travel above this is a teleport, not driving
	constexpr float kMaxSpeed = 8000;
	constexpr unsigned kMaxSaved = 4096;

	inline float Unit(float value) { return value < 0 ? 0 : value > 1 ? 1 : value; }
	inline bool Valid(float dirt) { return std::isfinite(dirt) && dirt >= 0 && dirt <= 1; }

	inline float Drive(float dirt, float distance, unsigned dustyWheels, unsigned groundedWheels, float dt)
	{
		if (!Valid(dirt) || !std::isfinite(distance) || distance <= 0 || !std::isfinite(dt) || dt <= 0
			|| distance > kMaxSpeed * dt + 16 || !groundedWheels || dustyWheels > groundedWheels) return dirt;
		return Unit(dirt + distance / kDirtyDistance * dustyWheels / groundedWheels);
	}

	inline float Rain(float dirt, float seconds)
	{
		if (!Valid(dirt) || !std::isfinite(seconds) || seconds <= 0) return dirt;
		return Unit(dirt - seconds / kRainWashSeconds);
	}

	inline float Opacity(float dirt) { return Valid(dirt) && dirt >= kVisible ? dirt : 0; }
	inline bool Washable(float dirt) { return Valid(dirt) && dirt >= kVisible; }

	inline std::uint32_t Save(float dirt) { return Valid(dirt) ? static_cast<std::uint32_t>(dirt * 10000 + .5f) : 0; }
	inline float Load(std::uint32_t saved) { return saved <= 10000 ? saved / 10000.0f : 0; }
	inline bool RecordShape(unsigned version, unsigned length, unsigned count)
	{
		return version == 1 && count <= kMaxSaved && length == 4 + count * 8;
	}
}
