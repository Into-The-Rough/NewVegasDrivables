#pragma once

namespace CameraMotionPolicy
{
	enum Mode : unsigned
	{
		kFull = 0,
		kReduced = 1,
		kOff = 2,
		kSteady = kOff,
	};

	inline Mode Resolve(unsigned value)
	{
		return value <= kOff ? (Mode)value : kFull;
	}

	inline bool SteadyChase(unsigned mode)
	{
		return Resolve(mode) == kOff;
	}

	inline float SteadyYawRate(float rate)
	{
		float soft = rate * 0.65f;
		if (soft < 0.75f) return 0.75f;
		return soft > 3.0f ? 3.0f : soft;
	}

	inline float MotionScale(unsigned mode)
	{
		switch (Resolve(mode)) {
		case kReduced: return 0.5f;
		case kOff: return 0;
		default: return 1.0f;
		}
	}

	inline float PullbackScale(unsigned mode)
	{
		return Resolve(mode) == kOff ? 0 : 1.0f;
	}

	inline bool AllowsAutoRecenter(unsigned mode)
	{
		return Resolve(mode) != kOff;
	}

	inline float RoadShakeScale(unsigned mode, unsigned enabled)
	{
		return enabled ? MotionScale(mode) : 0;
	}

	inline float ImpactScale(unsigned mode, unsigned enabled)
	{
		return enabled ? MotionScale(mode) : 0;
	}

	inline float FovScale(unsigned mode, unsigned enabled)
	{
		return enabled ? MotionScale(mode) : 0;
	}

	inline float RollScale(unsigned mode, unsigned enabled)
	{
		return enabled ? MotionScale(mode) : 0;
	}

	inline bool AllowsDirector(unsigned mode, unsigned enabled,
		bool authored, bool aiming)
	{
		return Resolve(mode) == kFull && enabled && authored && !aiming;
	}

	inline bool AllowsImpactBlur(unsigned mode, unsigned enabled)
	{
		return Resolve(mode) == kFull && enabled;
	}

	inline bool AllowsJumpSlowmo(unsigned mode, unsigned enabled)
	{
		return Resolve(mode) == kFull && enabled;
	}
}
