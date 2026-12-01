#pragma once

#include <cmath>

namespace WheelSurfaceFx
{
	struct Input
	{
		bool supported = false;
		unsigned char surface = 0;
		bool surfaceResolved = false;
		bool water = false;
		float travelSpeed = 0;
		float treadSpeed = 0;
		float slipLong = 0;
		float slipLat = 0;
		float normalLoad = 0;
		float referenceLoad = 0;
		float wheelRadius = 34.5f;
		float pulse = 0;
		bool singleTrack = false;
		bool motorcycle = false;
	};

	struct Output
	{
		float smoke = 0;
		float dust = 0;
	};

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : value > high ? high : value;
	}

	inline float Max(float a, float b)
	{
		return a > b ? a : b;
	}

	inline float AdvanceDonutSmoke(float& buildup, float smoke, bool active, float dt)
	{
		constexpr float kBuildSeconds = 6.0f;
		constexpr float kFadeSeconds = 1.5f;
		constexpr float kGain = 0.65f;
		constexpr float kMaxScale = 2.0f;
		float step = std::isfinite(dt) ? Clamp(dt, 0, 0.1f) : 0;
		buildup = Clamp(buildup + step * (active && smoke > 0
			? 1.0f / kBuildSeconds : -1.0f / kFadeSeconds), 0, 1);
		//keep the existing surface gate and never shrink an already larger effect
		return Max(smoke, Clamp(smoke * (1 + kGain * buildup), 0, kMaxScale));
	}

	inline Output Resolve(const Input& input)
	{
		Output output;
		if (!input.supported || !input.surfaceResolved || input.water)
			return output;

		float travelSpeed = std::fabs(input.travelSpeed);
		float speed = Max(travelSpeed, std::fabs(input.treadSpeed));
		float slipLong = std::fabs(input.slipLong);
		float slipLat = std::fabs(input.slipLat);
		bool slipping = slipLong > 0.12f || (slipLat > 0.10f && travelSpeed > 3.0f);
		float base = 0;
		if (input.surface == 0) {
			if (speed > 3.0f)
				base = Clamp(0.35f + (speed - 3.0f) * (0.65f / 17.0f), 0.35f, 1.0f);
			if (slipping) base = Max(base, 2.0f);
			base = Max(base, Clamp(input.pulse, 0, 2.0f));
		}
		else if (input.surface == 1 && slipping) {
			base = 2.0f;
		}
		if (base <= 0) return output;

		float loadRatio = input.referenceLoad > 1.0f
			? input.normalLoad / input.referenceLoad : 1.0f;
		float loadScale = std::sqrt(Clamp(loadRatio, 0.25f, 1.60f));
		float radiusScale = std::sqrt(Clamp(input.wheelRadius / 34.5f, 0.55f, 1.60f));
		float classScale = input.motorcycle ? 0.72f : input.singleTrack ? 0.48f : 1.0f;
		float scale = Clamp(base * loadScale * radiusScale * classScale, 0, 2.4f);
		if (input.surface == 0) output.dust = scale;
		else output.smoke = scale;
		return output;
	}

	inline float TandemEmitterScale(float scale, bool firstActive,
		bool secondActive, bool secondEmitter)
	{
		if (secondEmitter ? !secondActive : !firstActive) return 0;
		return firstActive && secondActive ? scale * 0.60f : scale;
	}

	inline void TriggerPulse(float& pulse, float strength)
	{
		if (strength > pulse) pulse = Clamp(strength, 0, 2.0f);
	}

	inline void DecayPulse(float& pulse, float dt)
	{
		pulse -= Clamp(dt, 0, 0.1f) * 3.5f;
		if (pulse < 0) pulse = 0;
	}
}
