#pragma once
#include <algorithm>
#include <cmath>
#include "HoverDynamics.h"

namespace HoverBikeHandling
{
	constexpr float kLowSpeedAccel = 13;
	constexpr float kTaperStart = 10;
	constexpr float kTaperEnd = 24;

	inline float BoostGain(float ratio)
	{
		return 1 + 3 * (std::isfinite(ratio) ? HoverDynamics::Clamp(ratio, 1, 1.5f) - 1 : 0);
	}

	inline float Acceleration(float speed, float base, float boostRatio = 1)
	{
		if (!std::isfinite(speed) || !std::isfinite(base) || base <= 0) return 0;
		float low = base > kLowSpeedAccel ? base : kLowSpeedAccel;
		float taper = HoverDynamics::Clamp((std::fabs(speed) - kTaperStart) / (kTaperEnd - kTaperStart), 0, 1);
		return (low + (base - low) * taper) * BoostGain(boostRatio);
	}

	//integrate the speed-dependent law exactly so prediction and publication share a time base
	inline float SpeedGain(float speed, float base, float boostRatio, float dt)
	{
		if (!std::isfinite(speed) || !std::isfinite(base) || base <= 0
			|| !std::isfinite(dt) || dt <= 0) return 0;
		double value = std::fabs(speed), initial = value, remaining = dt;
		double gain = BoostGain(boostRatio), high = base * gain;
		double low = (base > kLowSpeedAccel ? base : kLowSpeedAccel) * gain;
		if (value < kTaperStart) {
			double span = (kTaperStart - value) / low;
			double used = remaining < span ? remaining : span;
			value += low * used;
			remaining -= used;
		}
		if (remaining > 0 && value < kTaperEnd && low > high) {
			double slope = (low - high) / (kTaperEnd - kTaperStart);
			double acceleration = low - slope * (value - kTaperStart);
			double span = std::log(acceleration / high) / slope;
			double used = remaining < span ? remaining : span;
			value += acceleration * -std::expm1(-slope * used) / slope;
			remaining -= used;
		}
		value += high * remaining;
		return static_cast<float>(value - initial);
	}

	inline float StepAcceleration(float speed, float base, float boostRatio, float dt)
	{
		return std::isfinite(dt) && dt > 0 ? SpeedGain(speed, base, boostRatio, dt) / dt : 0;
	}

	inline float AdvanceSpeed(float actual, float target, float base, float boostRatio, float dt)
	{
		if (!std::isfinite(actual) || !std::isfinite(target)) return 0;
		//braking and direction changes retain the configured rate; the extra punch is propulsion only
		bool accelerating = actual * target >= 0 && std::fabs(target) > std::fabs(actual);
		float step = accelerating ? SpeedGain(actual, base, boostRatio, dt)
			: std::isfinite(base) && base > 0 && std::isfinite(dt) && dt > 0 ? base * BoostGain(boostRatio) * dt : 0;
		return HoverDynamics::Approach(actual, target, step);
	}

	struct SteeringParams
	{
		float forwardMax, reverseMax, acceleration;
		float grip, yawLow, yawHigh, yawFade, response, boostRatio;
	};

	inline HoverDynamics::PlanarMotion AdvancePlanar(HoverDynamics::State& state,
		float forward, float left, float throttle, float brake, float steering,
		float dt, const SteeringParams& p)
	{
		using HoverDynamics::Clamp;
		HoverDynamics::PlanarMotion out;
		if (!std::isfinite(forward) || !std::isfinite(left) || !std::isfinite(throttle)
			|| !std::isfinite(brake) || !std::isfinite(steering) || !std::isfinite(dt)
			|| dt <= 0 || !std::isfinite(state.yawRate)
			|| !std::isfinite(p.forwardMax) || !std::isfinite(p.reverseMax)
			|| !std::isfinite(p.acceleration) || !std::isfinite(p.grip)
			|| !std::isfinite(p.yawLow) || !std::isfinite(p.yawHigh)
			|| !std::isfinite(p.yawFade) || !std::isfinite(p.response)
			|| !std::isfinite(p.boostRatio)) {
			state.yawRate = 0;
			return out;
		}
		dt = Clamp(dt, 0, .05f);
		throttle = Clamp(throttle, -1, 1);
		brake = Clamp(brake, 0, 1);
		steering = Clamp(steering, -1, 1);
		float speed = std::hypot(forward, left);
		float direction = forward < -.15f || (std::fabs(forward) <= .15f && throttle < 0) ? -1.f : 1.f;
		float fade = Clamp(speed / Clamp(p.yawFade, 1, 50), 0, 1);
		float low = Clamp(p.yawLow, 5, 120), high = Clamp(p.yawHigh, 5, low);
		float limit = low + (high - low) * fade;
		float boostSpeed = Clamp((speed - p.forwardMax) / (std::max)(p.forwardMax * .5f, 1.f), 0, 1);
		limit *= 1 - .2f * boostSpeed;
		float targetYaw = -steering * limit * .0174532925f * direction;
		float response = Clamp(p.response, .5f, 15);
		if (targetYaw * state.yawRate < 0) response *= 2;
		else if (std::fabs(targetYaw) < std::fabs(state.yawRate)) response *= 1.5f;
		state.yawRate += (targetYaw - state.yawRate) * -std::expm1(-response * dt);
		out.yawRate = state.yawRate;
		out.headingDelta = -out.yawRate * dt;
		float target = throttle >= 0 ? throttle * (std::max)(p.forwardMax, 0.f) * Clamp(p.boostRatio, 1, 1.5f)
			: throttle * (std::max)(p.reverseMax, 0.f);
		float signedSpeed = speed * direction;
		if (brake > .01f)
			signedSpeed = HoverDynamics::Approach(signedSpeed, 0,
				(std::max)(p.acceleration, 0.f) * (1 + brake * 2.5f) * dt);
		else if (std::fabs(throttle) < .05f)
			signedSpeed = HoverDynamics::Approach(signedSpeed, 0, (std::max)(p.acceleration, 0.f) * .1f * dt);
		else signedSpeed = AdvanceSpeed(signedSpeed, target, p.acceleration, p.boostRatio, dt);
		//rotate momentum toward travel, preserving its magnitude; banking never steers the hull
		float slip = speed > .001f ? std::atan2(left * direction, forward * direction) : 0;
		float angle = slip * std::exp(-Clamp(p.grip, .1f, 8) * dt) + out.yawRate * dt;
		out.forward = signedSpeed * std::cos(angle);
		out.left = signedSpeed * std::sin(angle);
		out.accelerationLong = (out.forward - forward) / dt;
		out.accelerationLat = (out.left - left) / dt;
		return out;
	}

	inline float Bank(float forward, float yawRate)
	{
		if (!std::isfinite(forward) || !std::isfinite(yawRate)) return 0;
		return HoverDynamics::Clamp(-std::atan(forward * yawRate / 9.81f) * .4f, -.4f, .4f);
	}
}
