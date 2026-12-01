#pragma once

#include <cmath>

namespace DashboardPolicy
{
	enum SpeedUnits : unsigned
	{
		kMph = 0,
		kKmh = 1,
	};

	enum RoadMode : unsigned
	{
		kFull = 0,
		kCompact = 1,
		kOff = 2,
	};

	inline SpeedUnits Units(unsigned value)
	{
		return value == kKmh ? kKmh : kMph;
	}

	inline RoadMode Mode(unsigned value)
	{
		return value <= kOff ? (RoadMode)value : kFull;
	}

	inline float DisplaySpeed(float gameUnitsPerSecond, unsigned units)
	{
		float metresPerSecond = std::fabs(gameUnitsPerSecond) / 70.0f;
		return Units(units) == kKmh
			? metresPerSecond * 3.6f
			: metresPerSecond * 2.23693629f;
	}

	inline float DialMaximum(unsigned units)
	{
		return Units(units) == kKmh ? 130.0f : 80.0f;
	}

	inline float DialFraction(float displaySpeed, unsigned units)
	{
		float fraction = displaySpeed / DialMaximum(units);
		return fraction < 0 ? 0 : (fraction > 1 ? 1 : fraction);
	}

	inline bool RoadVisible(unsigned mode)
	{
		return Mode(mode) != kOff;
	}

	inline float RoadScale(unsigned mode)
	{
		return Mode(mode) == kCompact ? 0.75f : 1.0f;
	}

	struct BootState
	{
		float elapsed = 0;
		bool active = false;
	};

	struct BootFrame
	{
		float alpha = 1.0f;
		float sweep = 0;
		bool lampTest = false;
		bool active = false;
	};

	inline float Smooth(float value)
	{
		if (value < 0) value = 0;
		else if (value > 1) value = 1;
		return value * value * (3.0f - 2.0f * value);
	}

	inline void BeginBoot(BootState& state, bool enabled)
	{
		state.elapsed = 0;
		state.active = enabled;
	}

	inline BootFrame AdvanceBoot(BootState& state, float dt, bool cameraReady)
	{
		BootFrame frame;
		if (!state.active) return frame;
		frame.alpha = 0;
		frame.active = true;
		if (!cameraReady) return frame;
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		else if (dt > 0.1f) dt = 0.1f;
		state.elapsed += dt;
		if (state.elapsed >= 0.62f) {
			state.active = false;
			return BootFrame();
		}
		frame.alpha = Smooth(state.elapsed / 0.16f);
		frame.lampTest = state.elapsed < 0.50f;
		if (state.elapsed < 0.25f)
			frame.sweep = Smooth((state.elapsed - 0.05f) / 0.20f);
		else
			frame.sweep = 1.0f - Smooth((state.elapsed - 0.25f) / 0.30f);
		return frame;
	}
}
