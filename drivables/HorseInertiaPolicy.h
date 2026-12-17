#pragma once
#include <cmath>

namespace HorseInertiaPolicy
{
	inline float Clamp(float value, float limit)
	{
		return value < -limit ? -limit : value > limit ? limit : value;
	}

	struct WeightShift {
		float roll = 0;

		void Step(float phase, float speed, bool trot, float turn, float dt)
		{
			if (!std::isfinite(dt) || dt <= 0 || dt > .1f) {
				roll = 0;
				return;
			}
			float target = 0;
			if (phase >= 0 && phase <= 1 && std::isfinite(speed) && speed > 0 && std::isfinite(turn)) {
				//leftmost saddle phases from the first harmonic of mtforward and mtfastforward
				float left = trot ? .074f : .150f;
				float angle = trot ? .013f : .023f;
				float travel = Clamp(speed / 72.f, 1.f);
				float balance = 1 - .55f * Clamp(std::fabs(turn) / .055f, 1.f);
				target = angle * travel * balance * std::cos(6.2831853f * (phase - left));
			}
			roll += (target - roll) * (1 - std::exp(-dt / .065f));
			if (!target && std::fabs(roll) < .0001f) roll = 0;
		}
	};

	struct CanterFlex {
		float quick = 0, slow = 0, pitch = 0;
		bool tracking = false;

		void Settle(float dt)
		{
			tracking = false;
			pitch *= std::exp(-dt / .055f);
			if (std::fabs(pitch) < .0001f) pitch = 0;
		}

		void Step(float forward, float up, float dt)
		{
			if (!std::isfinite(dt) || dt <= 0 || dt > .1f) {
				*this = {};
				return;
			}
			if (!std::isfinite(forward) || !std::isfinite(up) || up < .4f || up > 1.01f || std::fabs(forward) > 1.01f) {
				Settle(dt);
				return;
			}
			//the lower spine's local x axis points up in the seated pose
			float lean = std::atan2(forward, up);
			if (!tracking) {
				quick = slow = lean;
				tracking = true;
			}
			//follow the stride without fighting a sustained forward lean
			float gain = 1 - std::exp(-dt / .020f);
			quick += (lean - quick) * gain;
			slow += (lean - slow) * (1 - std::exp(-dt / .130f));
			float target = Clamp(.5f * (quick - slow), .075f);
			pitch += (target - pitch) * gain;
		}
	};

	struct Spring
	{
		float angle = 0, velocity = 0;
		void Step(float target, float dt)
		{
			//closed-form underdamped spring, 1.7 hz and damping ratio .8
			constexpr float omega = 10.681415f, decayRate = omega * .8f, damped = omega * .6f;
			float displacement = angle - target;
			float c = std::cos(damped * dt), s = std::sin(damped * dt);
			float decay = std::exp(-decayRate * dt);
			angle = target + decay * (displacement * c + (velocity + decayRate * displacement) * s / damped);
			velocity = decay * (velocity * c - (decayRate * velocity + omega * omega * displacement) * s / damped);
			if (std::fabs(angle) > .075f) { angle = Clamp(angle, .075f); velocity = 0; }
		}
	};
	struct State
	{
		Spring pitch, roll;
		float x = 0, y = 0, vx = 0, vy = 0, ax = 0, ay = 0;
		unsigned samples = 0;
		void Step(float px, float py, float heading, float dt, bool airborne = false)
		{
			if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(heading)
				|| !std::isfinite(dt) || dt <= 0 || dt > .1f) { *this = {}; return; }
			if (!samples) { x = px; y = py; samples = 1; return; }
			float nextX = (px - x) / dt, nextY = (py - y) / dt;
			x = px; y = py;
			//teleports and discontinuous attachment changes must not create a kick
			if (nextX * nextX + nextY * nextY > 1500.0f * 1500.0f) { *this = {}; return; }
			if (samples == 1) { vx = nextX; vy = nextY; samples = 2; return; }
			float gain = 1 - std::exp(-dt / .12f);
			//coast on the spring in flight and keep the velocity sample current for landing
			float targetX = airborne ? 0 : Clamp((nextX - vx) / dt, 1400);
			float targetY = airborne ? 0 : Clamp((nextY - vy) / dt, 1400);
			ax += (targetX - ax) * gain;
			ay += (targetY - ay) * gain;
			vx = nextX; vy = nextY;
			float s = std::sin(heading), c = std::cos(heading);
			//engine heading zero faces +y; pivot +x is right, +y is forward
			float forward = ax * s + ay * c, right = ax * c - ay * s;
			pitch.Step(Clamp(forward / 300, 1) * .065f, dt);
			roll.Step(-Clamp(right / 300, 1) * .055f, dt);
		}
	};
}
