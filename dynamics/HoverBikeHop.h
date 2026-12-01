#pragma once

#include <cmath>

namespace HoverBikeHop
{
	constexpr float kLift = 140.0f;
	constexpr float kRiseSeconds = .35f;
	constexpr float kHangSeconds = .65f;
	constexpr float kFallSeconds = .8f;
	constexpr float kSettleSeconds = .2f;
	constexpr float kSettleGap = 24.0f;
	constexpr float kSettleSpeed = 1.0f;
	constexpr float kBufferSeconds = .15f;
	constexpr float kLandingGap = 48;
	constexpr float kLandingFallSpeed = 4;

	struct State
	{
		float elapsed = -1;
		float settled = 0;
		float hang = kHangSeconds;
		float buffered = 0;
		bool held = true;
		bool armed = false;
		bool bufferArmed = false;
		bool departed = false;
	};

	inline bool Settled(bool supported, float gap, float hoverHeight, float verticalSpeed)
	{
		return supported && std::isfinite(gap) && std::isfinite(hoverHeight)
			&& std::isfinite(verticalSpeed) && std::fabs(gap - hoverHeight) <= kSettleGap
			&& std::fabs(verticalSpeed) <= kSettleSpeed;
	}

	inline bool NearLanding(bool freshSupport, float gap, float hoverHeight, float verticalSpeed)
	{
		return freshSupport && std::isfinite(gap) && std::isfinite(hoverHeight)
			&& std::isfinite(verticalSpeed) && gap >= hoverHeight - kSettleGap
			&& gap <= hoverHeight + kLandingGap && verticalSpeed >= -kLandingFallSpeed && verticalSpeed <= 0;
	}

	inline void Launch(State& s, float hang)
	{
		s.hang = !std::isfinite(hang) ? kHangSeconds : hang < 0 ? 0 : hang > 1.5f ? 1.5f : hang;
		s.elapsed = 0;
		s.settled = s.buffered = 0;
		s.armed = s.departed = false;
	}

	//the flight servo owns motion and collision; this is only a finite clearance request
	inline float Update(State& s, bool held, bool enabled, bool settled, float dt,
		float hang = kHangSeconds, bool nearLanding = false)
	{
		bool pressed = held && !s.held;
		s.held = held;
		if (!enabled || !std::isfinite(dt) || dt <= 0) {
			s = State();
			s.held = held;
			return 0;
		}
		if (!settled) s.departed = true;
		s.buffered = nearLanding && dt <= .2f ? (s.buffered > dt ? s.buffered - dt : 0) : 0;
		bool falling = s.elapsed < 0 || s.elapsed >= kRiseSeconds + s.hang;
		if (pressed && nearLanding && falling && s.bufferArmed && s.departed && dt <= .2f)
			s.buffered = kBufferSeconds;
		if (s.buffered > 0 && settled && nearLanding && falling) {
			Launch(s, hang);
			return 0;
		}
		if (s.elapsed >= 0) {
			s.elapsed += dt;
			if (s.elapsed >= kRiseSeconds + s.hang + kFallSeconds) s.elapsed = -1;
			s.settled = 0;
		}
		else {
			s.settled = settled ? s.settled + dt : 0;
			if (s.settled > kSettleSeconds) s.settled = kSettleSeconds;
			if (!settled) s.armed = false;
			if (s.settled >= kSettleSeconds && !held) s.armed = s.bufferArmed = true;
			if (pressed && s.armed && settled) {
				Launch(s, hang);
			}
		}
		if (s.elapsed < 0) return 0;
		float amount = s.elapsed < kRiseSeconds ? s.elapsed / kRiseSeconds
			: s.elapsed < kRiseSeconds + s.hang ? 1.0f
			: (kRiseSeconds + s.hang + kFallSeconds - s.elapsed) / kFallSeconds;
		return kLift * amount * amount * (3 - 2 * amount);
	}

	inline bool Thrusting(const State& s)
	{
		return s.elapsed >= 0 && s.elapsed < kRiseSeconds + s.hang;
	}
}
