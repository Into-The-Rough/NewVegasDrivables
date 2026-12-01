#pragma once
#include "FlightShellTypes.h"
#include "HoverDynamics.h"

namespace HoverBikeDodge
{
	constexpr float kTapSeconds = .26f;
	constexpr float kBurstSeconds = .4f;
	constexpr float kDefaultCooldown = 2;
	constexpr float kDefaultDistance = 2.16f;
	constexpr float kMinDistance = .5f, kMaxDistance = 4;
	constexpr float kMinCooldown = 0, kMaxCooldown = 10;
	constexpr unsigned kCastReserve = 2;

	struct State
	{
		float tap[2] = {}, cooldown = 0, remaining = 0;
		float rightX = 1, rightY = 0, forwardX = 0, forwardY = 0;
		float sideSpeed = 0, cooldownSeconds = kDefaultCooldown;
		int direction = 0;
		unsigned serial = 0;
		bool held[2] = {}, pending = false, active = false;
	};

	inline bool Busy(const State& s) { return s.pending || s.active; }

	inline void Cancel(State& s)
	{
		s.pending = s.active = false;
		s.remaining = 0;
	}

	inline void Input(State& s, bool left, bool right, bool enabled, float dt)
	{
		bool held[2] = {left, right};
		if (!enabled || !std::isfinite(dt) || dt <= 0 || dt > .2f) {
			unsigned serial = s.serial;
			s = State(); s.serial = serial;
			s.held[0] = left; s.held[1] = right;
			return;
		}
		s.cooldown = HoverDynamics::Approach(s.cooldown, 0, dt);
		for (unsigned i = 0; i < 2; ++i) {
			s.tap[i] = HoverDynamics::Approach(s.tap[i], 0, dt);
			if (held[i] && !s.held[i] && !held[1-i] && !Busy(s) && s.cooldown <= 0) {
				if (s.tap[i] > 0) {
					s.direction = i ? 1 : -1;
					s.pending = true;
					s.tap[0] = s.tap[1] = 0;
				}
				else { s.tap[i] = kTapSeconds; s.tap[1-i] = 0; }
			}
			s.held[i] = held[i];
		}
		if (left && right) s.tap[0] = s.tap[1] = 0;
	}

	inline void Aim(State& s, float yaw, const FlightShell::Vec3& velocity, float distance, float cooldown)
	{
		s.sideSpeed = (std::isfinite(distance) ? HoverDynamics::Clamp(distance, kMinDistance, kMaxDistance)
			: kDefaultDistance) / kBurstSeconds;
		s.cooldownSeconds = std::isfinite(cooldown) ? HoverDynamics::Clamp(cooldown, kMinCooldown, kMaxCooldown)
			: kDefaultCooldown;
		s.rightX = std::cos(yaw); s.rightY = -std::sin(yaw);
		float forward = velocity.x * -s.rightY + velocity.y * s.rightX;
		s.forwardX = -s.rightY * forward; s.forwardY = s.rightX * forward;
	}

	inline FlightShell::Vec3 Velocity(const State& s, float vertical, float dt)
	{
		float fraction = s.pending ? 1 : HoverDynamics::Clamp(s.remaining / dt, 0, 1);
		float side = s.direction * s.sideSpeed * fraction;
		return {s.forwardX + s.rightX * side, s.forwardY + s.rightY * side, vertical};
	}

	inline bool Clear(const FlightShell::CastResult& result)
	{
		return result.valid && !result.startOverlap && !result.hasObstruction && !result.trafficVeto;
	}

	inline void Commit(State& s, float dt)
	{
		if (s.pending) {
			s.pending = false; s.active = true;
			s.remaining = kBurstSeconds; s.cooldown = s.cooldownSeconds;
			++s.serial;
		}
		s.remaining = HoverDynamics::Approach(s.remaining, 0, dt);
	}
}
