#pragma once

#include <cmath>

namespace HoverDynamics
{
	struct State
	{
		float yawRate = 0;
		float height = 0;
		float heightVelocity = 0;
		float phase = 0;
	};

	struct PlanarMotion
	{
		float forward = 0;
		float left = 0;
		float yawRate = 0;
		float headingDelta = 0;
		float accelerationLong = 0;
		float accelerationLat = 0;
	};

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : (value > high ? high : value);
	}

	inline float Approach(float value, float target, float step)
	{
		if (value < target) return value + step < target ? value + step : target;
		return value - step > target ? value - step : target;
	}

	inline PlanarMotion AdvancePlanar(State& state, float forward, float left,
		float throttle, float serviceBrake, float handbrake, float steering,
		float dt, float forwardMax, float reverseMax, float acceleration,
		float lateralDamping, float yawRateLow, float yawRateHigh,
		float yawFadeSpeed, float yawResponse, float hoverAuthority = 0.28f)
	{
		PlanarMotion out;
		if (!std::isfinite(forward) || !std::isfinite(left)
			|| !std::isfinite(throttle) || !std::isfinite(serviceBrake)
			|| !std::isfinite(handbrake) || !std::isfinite(steering)
			|| !std::isfinite(dt) || dt <= 0 || !std::isfinite(forwardMax)
			|| !std::isfinite(reverseMax) || !std::isfinite(acceleration)
			|| !std::isfinite(lateralDamping) || !std::isfinite(yawRateLow)
			|| !std::isfinite(yawRateHigh) || !std::isfinite(yawFadeSpeed)
			|| !std::isfinite(yawResponse)) {
			state.yawRate = 0;
			return out;
		}
		dt = Clamp(dt, 0, 0.05f);
		forwardMax = forwardMax > 0 ? forwardMax : 0;
		reverseMax = reverseMax > 0 ? reverseMax : 0;
		acceleration = acceleration > 0 ? acceleration : 0;
		lateralDamping = lateralDamping > 0 ? lateralDamping : 0;
		yawRateLow = yawRateLow > 0 ? yawRateLow : 0;
		yawRateHigh = Clamp(yawRateHigh, 0, yawRateLow);
		yawFadeSpeed = yawFadeSpeed > 0 ? yawFadeSpeed : 0.01f;
		yawResponse = yawResponse > 0 ? yawResponse : 0;
		throttle = Clamp(throttle, -1.0f, 1.0f);
		float brake = Clamp(serviceBrake > handbrake ? serviceBrake : handbrake, 0, 1.0f);
		float speed = std::sqrt(forward * forward + left * left);
		float speedBlend = Clamp(speed / yawFadeSpeed, 0, 1.0f);
		float yawLimit = yawRateLow + (yawRateHigh - yawRateLow) * speedBlend;
		float steer = Clamp(steering / 0.75f, -1.0f, 1.0f);
		float direction = forward < -0.15f || (std::fabs(forward) <= 0.15f && throttle < 0)
			? -1.0f : 1.0f;
		//a bike needs rolling speed to steer, a rotorcraft yaws on its tail at hover
		hoverAuthority = std::isfinite(hoverAuthority) ? Clamp(hoverAuthority, 0, 1.0f) : 0.28f;
		float authority = hoverAuthority + (1.0f - hoverAuthority) * Clamp(speed / 3.0f, 0, 1.0f);
		float desiredYaw = -steer * yawLimit * 0.0174532925f * direction * authority;
		float yawGain = 1.0f - std::exp(-yawResponse * dt);
		state.yawRate += (desiredYaw - state.yawRate) * yawGain;
		out.yawRate = state.yawRate;
		out.headingDelta = -state.yawRate * dt;
		float ch = std::cos(out.headingDelta);
		float sh = std::sin(out.headingDelta);
		float inertialForward = ch * forward - sh * left;
		float inertialLeft = sh * forward + ch * left;
		float target = throttle >= 0 ? throttle * forwardMax : throttle * reverseMax;
		float rate = acceleration;
		if (brake > 0.01f) {
			target = 0;
			rate *= 1.0f + brake * 2.5f;
		}
		else if (std::fabs(throttle) < 0.05f)
			rate *= 0.10f;
		out.forward = Approach(inertialForward, target, rate * dt);
		out.left = inertialLeft * std::exp(-lateralDamping * dt);
		out.accelerationLong = (out.forward - forward) / dt;
		out.accelerationLat = (out.left - left) / dt + out.forward * out.yawRate;
		return out;
	}

	inline float AdvanceHeight(State& state, bool powered, bool supported,
		float speedFraction, float dt, float hoverHeight, float spring,
		float damping, float bobAmplitude, float bobFrequency)
	{
		if (!std::isfinite(dt) || dt <= 0 || !std::isfinite(hoverHeight)
			|| !std::isfinite(spring) || !std::isfinite(damping)
			|| !std::isfinite(bobAmplitude) || !std::isfinite(bobFrequency))
			return state.height;
		dt = Clamp(dt, 0, 0.05f);
		hoverHeight = hoverHeight > 0 ? hoverHeight : 0;
		spring = spring > 0 ? spring : 0;
		damping = damping > 0 ? damping : 0;
		bobAmplitude = bobAmplitude > 0 ? bobAmplitude : 0;
		bobFrequency = bobFrequency > 0 ? bobFrequency : 0;
		speedFraction = std::isfinite(speedFraction)
			? Clamp(speedFraction, 0, 1.0f) : 0;
		constexpr float tau = 6.283185307f;
		state.phase += tau * bobFrequency * dt;
		while (state.phase >= tau) state.phase -= tau;
		float bob = powered && supported
			? std::sin(state.phase) * bobAmplitude * (0.35f + 0.65f * speedFraction) : 0;
		float target = powered ? hoverHeight + bob : 0;
		float heightAcceleration = (target - state.height) * spring
			- state.heightVelocity * damping;
		float accelerationLimit = hoverHeight * spring * 1.5f + 60.0f;
		heightAcceleration = Clamp(heightAcceleration, -accelerationLimit, accelerationLimit);
		state.heightVelocity += heightAcceleration * dt;
		float velocityLimit = hoverHeight * 4.0f + 40.0f;
		state.heightVelocity = Clamp(state.heightVelocity, -velocityLimit, velocityLimit);
		state.height += state.heightVelocity * dt;
		float upper = hoverHeight + bobAmplitude + 16.0f;
		if (state.height < 0) {
			state.height = 0;
			if (state.heightVelocity < 0) state.heightVelocity = 0;
		}
		else if (state.height > upper) {
			state.height = upper;
			if (state.heightVelocity > 0) state.heightVelocity = 0;
		}
		return state.height;
	}
}
