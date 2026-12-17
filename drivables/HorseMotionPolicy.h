#pragma once
#include <cmath>

namespace HorseMotionPolicy
{
	struct Weights
	{
		float straight = 1;
		float left = 0;
		float right = 0;
	};

	constexpr float kMaxBendSpeed = 2.8f;
	constexpr float kBendResponse = 10.0f;

	inline bool ExtendFade(float clock, float remaining, float& start, float& end)
	{
		if (!std::isfinite(clock) || !std::isfinite(remaining) || !std::isfinite(start)
			|| !std::isfinite(end) || end <= clock || start >= end
			|| remaining <= end - clock + .0001f) return false;
		float level = std::fmin(1.0f, (end - clock) / (end - start));
		float nextStart = clock - remaining * (1 - level) / level;
		float nextEnd = clock + remaining;
		if (!std::isfinite(nextStart) || !std::isfinite(nextEnd)) return false;
		start = nextStart;
		end = nextEnd;
		return true;
	}

	struct Curve
	{
		float value = 0;
		float velocity = 0;

		Weights Step(float yawRate, float turnCapacity, float deadZone, float dt)
		{
			if (std::isfinite(dt) && dt > 0 && std::isfinite(yawRate)
				&& std::isfinite(turnCapacity) && turnCapacity > 0.001f) {
				if (dt > 0.1f) dt = 0.1f;
				float target = yawRate / turnCapacity;
				if (target < -1) target = -1;
				else if (target > 1) target = 1;
				float zone = std::isfinite(deadZone) && deadZone > 0 ? std::fmin(deadZone, 0.99f) : 0;
				float bend = std::fmax(0.0f, (std::fabs(target) - zone) / (1 - zone));
				float shaped = std::pow(bend, 1.35f);
				target = target < 0 ? -shaped : shaped;
				while (dt > 0) {
					float step = std::fmin(dt, 1.0f / 120);
					float error = value - target;
					float correction = velocity + kBendResponse * error;
					float decay = std::exp(-kBendResponse * step);
					float next = target + (error + correction * step) * decay;
					velocity = (velocity - kBendResponse * correction * step) * decay;
					float limit = kMaxBendSpeed * step;
					value += std::fmax(-limit, std::fmin(next - value, limit));
					velocity = std::fmax(-kMaxBendSpeed, std::fmin(velocity, kMaxBendSpeed));
					if (value < -1) {
						value = -1;
						velocity = 0;
					} else if (value > 1) {
						value = 1;
						velocity = 0;
					}
					dt -= step;
				}
			}
			return { 1 - std::fabs(value), value < 0 ? -value : 0, value > 0 ? value : 0 };
		}
	};
}
