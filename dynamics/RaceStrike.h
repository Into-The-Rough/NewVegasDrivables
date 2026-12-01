#pragma once
#include "RaceCore.h"

namespace RaceStrike
{
	constexpr float kCooldown = 4.0f, kStaggerSeconds = 0.7f, kGraceSeconds = 1.6f;
	constexpr float kDamage = 10.0f, kRemountDelay = 2.0f;
	constexpr unsigned kKnockChance = 25;
	constexpr float kAlongReach = 95, kSideMin = 45, kSideMax = 110, kHeightReach = 60;
	constexpr float kLookSideThreshold = .173648f;
	constexpr float kSteerSideThreshold = .1f;
	inline int LookSide(float heading, const RaceCore::Point& direction)
	{
		if (!std::isfinite(heading) || !RaceCore::Finite(direction)) return 0;
		float horizontal = std::hypot(direction.x, direction.y);
		if (horizontal < .001f) return 0;
		float across = (direction.x * std::cos(heading) - direction.y * std::sin(heading)) / horizontal;
		return across < -kLookSideThreshold ? -1 : across > kLookSideThreshold ? 1 : 0;
	}
	struct State {
		unsigned target = 0;
		int side = 0;
		float cooldown = 0, stagger = 0, grace = 0, age = 0;
		bool spent = false;
	};
	inline void Advance(State& state, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		dt = RaceCore::Clamp(dt, 0, .1f);
		state.cooldown = (std::max)(0.0f, state.cooldown - dt);
		state.stagger = (std::max)(0.0f, state.stagger - dt);
		state.grace = (std::max)(0.0f, state.grace - dt);
		if (state.side) {
			state.age += dt;
			if (state.age > 2.1f) { state.target = 0; state.side = 0; }
		}
	}
	inline int Reach(const RaceCore::Car& from, const RaceCore::Car& to)
	{
		using namespace RaceCore;
		if (!from.cycle || !to.cycle || !from.present || !to.present
			|| !Finite(from.p) || !Finite(to.p) || !std::isfinite(from.heading)
			|| !std::isfinite(to.heading) || !std::isfinite(from.speed) || !std::isfinite(to.speed)
			|| from.speed < 1.5f || to.speed < 1.5f || std::fabs(from.speed - to.speed) > 6
			|| std::cos(from.heading - to.heading) < .85f) return 0;
		Point delta = to.p - from.p;
		Point forward = { std::sin(from.heading), std::cos(from.heading), 0 };
		Point right = { forward.y, -forward.x, 0 };
		float along = Dot(delta, forward), across = Dot(delta, right);
		if (std::fabs(along) > kAlongReach || std::fabs(across) < kSideMin || std::fabs(across) > kSideMax
			|| std::fabs(delta.z) > kHeightReach) return 0;
		return across < 0 ? -1 : 1;
	}
	inline void Begin(State& state, unsigned target, int side)
	{
		state.target = target; state.side = side; state.age = 0; state.spent = false;
		state.cooldown = kCooldown;
	}
	inline bool Hit(State& attacker, State& victim)
	{
		if (!attacker.target || attacker.spent || victim.grace > 0) return false;
		attacker.spent = true;
		victim.stagger = kStaggerSeconds; victim.grace = kGraceSeconds;
		return true;
	}
}
