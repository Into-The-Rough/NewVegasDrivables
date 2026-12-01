#pragma once
#include "PlaneNavigation.h"

namespace PlaneAim {
	using namespace PlaneDynamics;

	inline bool Assisted(std::uint32_t preset)
	{
		return preset == DrivingDynamics::kHandlingBalanced || preset == DrivingDynamics::kHandlingArcade;
	}

	inline Vec Direction(Vec target, std::uint32_t preset)
	{
		if (!Assisted(preset) || !Finite(target) || Dot(target, target) < .0001f) return {1, 0, 0};
		bool arcade = preset == DrivingDynamics::kHandlingArcade;
		float yaw = Clamp(std::atan2(target.y, target.x), -(arcade ? 60 : 15) * kPi / 180, (arcade ? 60 : 15) * kPi / 180);
		float pitch = Clamp(std::atan2(target.z, std::hypot(target.x, target.y)), -(arcade ? 80 : 35) * kPi / 180, (arcade ? 25 : 10) * kPi / 180);
		return {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
	}

	struct Hold {
		PlaneNavigation::Cruise course;
		float speed = 0;
		bool held = false, blocked = false;
	};

	inline void Controls(Hold& hold, Pilot& pilot, bool aim, bool manual, bool rate)
	{
		if (!aim) {
			if (hold.course.active && rate) pilot = {};
			hold = {};
			return;
		}
		hold.held = true;
		if (manual) {
			if (hold.course.active && rate) pilot = {};
			hold.course = {};
			hold.blocked = true;
		}
	}

	inline bool Advance(Hold& hold, std::uint32_t preset, const Aircraft& spec,
		const State& state, Input& input, const PlaneNavigation::Flight& flight, bool allowed, float dt)
	{
		if (!hold.held || hold.blocked) return false;
		if (!Assisted(preset) || !allowed || !std::isfinite(dt) || dt <= 0 || dt > .25f
			|| !PlaneNavigation::Available(spec, state, input, flight)) {
			hold.course = {};
			hold.blocked = true;
			return false;
		}
		if (!hold.course.active) {
			PlaneNavigation::Engage(hold.course, flight);
			hold.speed = std::sqrt(Dot(input.velocity, input.velocity));
		}
		PlaneNavigation::Guide(spec, hold.course, state, input, flight, dt);
		input.airBrake = (std::max)(input.airBrake, Clamp((std::sqrt(Dot(input.velocity, input.velocity)) - hold.speed - 3) / 10, 0, 1));
		input.rate = false;
		return true;
	}
}
