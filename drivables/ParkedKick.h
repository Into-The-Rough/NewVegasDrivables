#pragma once

#include <cmath>

//a parked car sits on its springs. a bullet, a shove or a blast puts a little
//angular rate into the body and the spring rings it back over about a second
namespace ParkedKick
{
	constexpr float kStiffness = 60.0f;
	constexpr float kDamping = 7.0f;
	constexpr float kRatePerHit = 0.6f;
	constexpr float kMaxAngle = 0.08f;
	constexpr float kMaxRate = 1.2f;
	constexpr float kSettleAngle = 0.0005f;
	constexpr float kSettleRate = 0.003f;

	struct State
	{
		float roll = 0;
		float pitch = 0;
		float rollRate = 0;
		float pitchRate = 0;
	};

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : value > high ? high : value;
	}

	inline bool Active(const State& s)
	{
		return std::fabs(s.roll) > kSettleAngle || std::fabs(s.pitch) > kSettleAngle
			|| std::fabs(s.rollRate) > kSettleRate || std::fabs(s.pitchRate) > kSettleRate;
	}

	//local hit point in the car frame, x forward, y left. a hit ahead of the axle
	//centre dips the nose, a hit on the left side rolls the body over to the right
	inline void Hit(State& s, float localX, float localY, float strength,
		float halfLength, float halfTrack)
	{
		if (!std::isfinite(localX) || !std::isfinite(localY) || !std::isfinite(strength)
			|| !(strength > 0) || !(halfLength > 0) || !(halfTrack > 0))
			return;
		if (strength > 1.0f) strength = 1.0f;
		float lever = Clamp(localX / halfLength, -1.0f, 1.0f);
		float side = Clamp(localY / halfTrack, -1.0f, 1.0f);
		s.pitchRate = Clamp(s.pitchRate - lever * strength * kRatePerHit, -kMaxRate, kMaxRate);
		s.rollRate = Clamp(s.rollRate - side * strength * kRatePerHit, -kMaxRate, kMaxRate);
	}

	//semi implicit euler on a damped spring, returns false once the body has settled
	inline bool Update(State& s, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return Active(s);
		if (dt > 0.05f) dt = 0.05f;
		s.rollRate += (-kStiffness * s.roll - kDamping * s.rollRate) * dt;
		s.pitchRate += (-kStiffness * s.pitch - kDamping * s.pitchRate) * dt;
		s.roll = Clamp(s.roll + s.rollRate * dt, -kMaxAngle, kMaxAngle);
		s.pitch = Clamp(s.pitch + s.pitchRate * dt, -kMaxAngle, kMaxAngle);
		if (!Active(s)) {
			s = State();
			return false;
		}
		return true;
	}
}
