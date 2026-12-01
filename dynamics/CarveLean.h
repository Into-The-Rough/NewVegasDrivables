#pragma once

#include <cmath>

//a standing rider's lean into a turn, from how fast the travel line turns
namespace CarveLean {
	constexpr float kGravity = 9.81f;
	//radians the spine leans at most
	constexpr float kMost = 0.32f;
	//seconds the sideways acceleration settles over, a wheel contact's kick to the velocity is shorter
	constexpr float kSettle = 0.15f;
	//rad/s of the critically damped follower that takes the lean to what the acceleration asks, it has no step to give
	constexpr float kFollow = 10.0f;
	//m/s under which the travel line gives no lean, in full from twice that
	constexpr float kSlow = 0.5f;

	struct State {
		bool primed = false;
		float vx = 0, vy = 0, lateral = 0, lean = 0, rate = 0;
	};

	//velocity across the ground in metres a second, the lean is positive into a left turn
	inline float Step(State& s, float vx, float vy, float dt)
	{
		if (!std::isfinite(vx) || !std::isfinite(vy) || !(dt > 0.001f) || !(dt < 0.1f)) {
			s.primed = false;
			return s.lean;
		}
		float speed = std::sqrt(vx * vx + vy * vy), raw = 0;
		if (s.primed && speed > kSlow) {
			raw = (s.vx * (vy - s.vy) - s.vy * (vx - s.vx)) / (dt * speed);
			float share = (speed - kSlow) / kSlow;
			if (share < 1.0f) raw *= share;
		}
		s.vx = vx;
		s.vy = vy;
		s.primed = true;
		s.lateral += (raw - s.lateral) * (1.0f - std::exp(-dt / kSettle));
		float want = std::atan(s.lateral / kGravity);
		if (want > kMost) want = kMost;
		else if (want < -kMost) want = -kMost;
		float off = s.lean - want, carried = (s.rate + kFollow * off) * dt, decay = std::exp(-kFollow * dt);
		s.rate = (s.rate - kFollow * carried) * decay;
		s.lean = want + (off + carried) * decay;
		return s.lean;
	}
}
