#pragma once

#include <cmath>
#include <cstdint>

namespace CyclePolicy {
	constexpr float kKickDuration = 37.0f / 30.0f;
	constexpr float kKickContactBegin = .5f, kKickContactEnd = .666667f;

	enum State : std::uint8_t {
		kSNone, kSIdle, kSStartPush, kSRide, kSTurnL, kSTurnR,
		kSBrake,
		kSSprint,
		kSWheelie,
		kSJump,
		kSKickL,
		kSKickR,
		kSCoast,
		kSMount,
		kSDismount
	};

	enum Group : std::uint8_t {
		kGIdle, kGStartPush, kGRideSlow, kGRideMed, kGRideFast,
		kGTurnL,
		kGTurnR,
		kGBrake,
		kGSprint,
		kGWheelie,
		kGJump,
		kGKickL,
		kGKickR,
		kGMount,
		kGDismount,
		kGroupCount
	};

	struct Signals {
		float speedMS = 0;
		float topSpeedMS = 0;
		float steer = 0;
		float cadenceRPM = 60;
		bool pedalling = true;
		bool brake = false;
		bool sprint = false;
		bool wheelie = false;
		bool jump = false;
		bool airborne = false;
		bool standing = false;
	};

	struct Available {
		bool group[kGroupCount] = {};
	};

	struct Machine {
		std::uint8_t state = kSNone;
		float stateTime = 0;
		float coastHeld = 0;
		float sprintHeld = 0;
		float stand = 0;
	};

	struct Decision {
		bool request = false;
		std::uint8_t state = kSNone;
		std::uint8_t group = kGIdle;
	};

	inline void Clear(Machine& m)
	{
		m.state = kSNone;
	}

	inline Decision Request(Machine& m, std::uint8_t state, std::uint8_t group)
	{
		m.state = state;
		m.stateTime = 0;
		return {true, state, group};
	}

	inline void Advance(Machine& m, float dt)
	{
		if (std::isfinite(dt) && dt > 0) m.stateTime += dt;
	}

	constexpr float kStandRate = 4.0f;
	//the rider keeps his seat at the pace a foot can still go down, 2.5 m/s, and is fully up by 4
	constexpr float kStandFromMS = 2.5f, kStandFullMS = 4.0f;

	//0 in the saddle to 1 out of it, a kick holds what the ride had
	inline void Stand(Machine& m, const Signals& in, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0 || m.state == kSKickL || m.state == kSKickR) return;
		float target = 0;
		if (in.standing && (m.state == kSSprint || m.state == kSCoast) && std::isfinite(in.speedMS))
			target = (in.speedMS - kStandFromMS) / (kStandFullMS - kStandFromMS);
		if (target < 0) target = 0;
		else if (target > 1) target = 1;
		float step = dt * kStandRate;
		m.stand += (target - m.stand) * (step < 1 ? step : 1);
	}

	inline Decision Step(Machine& m, const Signals& in, float dt, const Available& have, bool seenActive)
	{
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		if (m.state == kSKickL || m.state == kSKickR) {
			if (in.airborne || (seenActive && m.stateTime > kKickDuration) || m.stateTime > 2.1f) Clear(m);
			else return {};
		}
		bool pedal = in.pedalling && !in.brake && !in.airborne;
		m.coastHeld = pedal ? 0 : m.coastHeld + dt;
		m.sprintHeld = pedal && in.sprint ? m.sprintHeld + dt : 0;
		bool moving = in.speedMS > (m.state == kSIdle ? 0.65f : 0.35f);
		std::uint8_t state = kSRide, group = kGRideSlow;
		if (!moving) {
			state = kSIdle;
			group = kGIdle;
		} else if (!pedal && (m.coastHeld >= .18f || m.state == kSNone || m.state == kSIdle)) {
			state = kSCoast;
			group = in.standing && have.group[kGSprint] ? kGSprint : kGIdle;
		} else if (!pedal && (m.state == kSRide || m.state == kSSprint)) {
			return {};
		} else if (pedal && (in.standing || m.sprintHeld >= .35f) && have.group[kGSprint]) {
			state = kSSprint;
			group = kGSprint;
		}
		return state != m.state && have.group[group] ? Request(m, state, group) : Decision{};
	}
}
