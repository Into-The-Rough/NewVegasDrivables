#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Drivables::HorseCoatPolicy
{
	constexpr unsigned kMaxSaved = 4096;
	constexpr float kDirtyDistance = 90000;
	constexpr float kBrushMinimum = .15f;
	constexpr float kBrushAmount = 1.0f;
	constexpr float kSweatSeconds = 60, kSweatRecoverySeconds = 240, kRainSeconds = 60;
	constexpr float kSweatLight = .15f, kSweatWorked = .55f;
	struct State
	{
		float dirt = 0, wet[3] = {}, sweat = 0;
	};
	struct Look
	{
		unsigned dirt = 0, extent = 0, intensity = 0, sweat = 0;
		float sheen = 0;
	};
	inline float Unit(float value) { return (std::max)(0.0f, (std::min)(1.0f, value)); }
	inline bool Valid(const State& value)
	{
		if (!std::isfinite(value.dirt) || value.dirt < 0 || value.dirt > 1
			|| !std::isfinite(value.sweat) || value.sweat < 0 || value.sweat > 1) return false;
		for (float wet : value.wet)
			if (!std::isfinite(wet) || wet < 0 || wet > 1) return false;
		return true;
	}
	inline unsigned Extent(float depth)
	{
		return !std::isfinite(depth) || depth <= 1 ? 0 : depth < 58 ? 1 : depth < 115 ? 2 : 3;
	}
	inline void Step(State& state, float dt, float distance, bool dusty, unsigned water, float rain = 0)
	{
		if (!Valid(state) || !std::isfinite(dt) || dt <= 0 || dt > 30
			|| !std::isfinite(distance) || distance < 0 || water > 3
			|| !std::isfinite(rain) || rain < 0 || rain > dt) return;
		float exposure = (std::min)(dt, 2.0f);
		for (unsigned i = 0; i < 3; ++i)
			state.wet[i] = Unit(state.wet[i] + (water > i ? exposure / 2 : rain / kRainSeconds - (dt - rain) / 180));
		if (water) {
			//shallow water cannot wash the upper body's remaining dirt away
			const float floor[] = { 0, .55f, .2f, 0 };
			state.dirt = (std::min)(state.dirt, (std::max)(floor[water], state.dirt - exposure / 30));
		}
		else if (dusty && dt <= 2 && distance <= 1600 * dt + 8)
			state.dirt = Unit(state.dirt + distance / kDirtyDistance * (1 - state.wet[0]));
	}
	inline void Sweat(State& state, float dt, float effortSeconds)
	{
		if (!Valid(state) || !std::isfinite(dt) || dt <= 0 || dt > 2
			|| !std::isfinite(effortSeconds) || effortSeconds < 0 || effortSeconds > dt) return;
		state.sweat = Unit(state.sweat + (effortSeconds > 0
			? effortSeconds / kSweatSeconds : -dt / kSweatRecoverySeconds));
	}
	inline Look Appearance(const State& state)
	{
		Look look;
		look.dirt = state.dirt < kBrushMinimum ? 0 : state.dirt < .65f ? 1 : 2;
		for (unsigned i = 0; i < 3; ++i)
			if (state.wet[i] > .05f) {
				look.extent = i + 1;
				look.intensity = state.wet[i] > .55f ? 2 : 1;
			}
		//partial soaking uses local normal-alpha coverage instead of whole-body sheen
		look.sheen = look.extent == 3 ? state.wet[2] : 0;
		if (look.extent != 3 && state.sweat > kSweatLight)
			look.sweat = state.sweat > kSweatWorked ? 2 : 1;
		return look;
	}
	inline std::uint32_t SaveDirt(const State& state)
	{
		return Valid(state) ? static_cast<std::uint32_t>(state.dirt * 10000 + .5f) : 0;
	}
	inline bool RecordShape(unsigned version, unsigned length, unsigned count)
	{
		return version == 1 && count <= kMaxSaved && length >= 4
			&& (length - 4) % 8 == 0 && count == (length - 4) / 8;
	}
}
