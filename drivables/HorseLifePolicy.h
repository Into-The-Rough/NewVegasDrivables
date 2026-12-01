#pragma once
#include <cmath>

namespace HorseLifePolicy
{
	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : value > high ? high : value;
	}
	struct State
	{
		float lastSpeed = 0, acceleration = 0, balance = 0, recovery = 0, resting = 0;
		bool sampled = false;

		void Step(float speed, float fatigue, float dt, bool eligible)
		{
			if (!std::isfinite(speed) || !std::isfinite(dt) || dt <= 0) return;
			if (!std::isfinite(fatigue)) fatigue = 0;
			if (!sampled || dt > .25f) {
				lastSpeed = speed;
				acceleration = balance = resting = 0;
				sampled = true;
				return;
			}
			float raw = (speed - lastSpeed) / dt;
			lastSpeed = speed;
			float targetRecovery = Clamp(fatigue * 1.5f, 0, 1);
			recovery += (targetRecovery - recovery) * (1 - std::exp(-dt / (targetRecovery > recovery ? 3.0f : 12.0f)));
			if (!eligible || !std::isfinite(raw) || std::fabs(raw) > 2000) {
				acceleration = balance = resting = 0;
				return;
			}
			acceleration += (raw - acceleration) * (1 - std::exp(-dt / .14f));
			float target = Clamp(acceleration / (acceleration > 0 ? 260.0f : 420.0f), -1, 1);
			float response = std::fabs(target) < std::fabs(balance) ? .4f : .18f;
			balance += (target - balance) * (1 - std::exp(-dt / response));
			resting = std::fabs(speed) < 3 ? resting + dt : 0;
		}

		void Weights(bool idle, float out[4], bool inertia = false) const
		{
			float amount = inertia ? 0 : Clamp(balance, -1, 1);
			out[1] = amount > 0 ? amount : 0;
			out[2] = amount < 0 ? -amount : 0;
			float neutral = 1 - std::fabs(amount);
			out[3] = idle ? neutral * Clamp(recovery, 0, 1) : 0;
			out[0] = neutral - out[3];
		}
	};
}
