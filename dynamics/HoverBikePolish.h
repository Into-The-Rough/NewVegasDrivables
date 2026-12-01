#pragma once
#include <algorithm>
#include <cmath>
#include "HoverDynamics.h"

namespace HoverBikePolish
{
	using HoverDynamics::Clamp;
	constexpr float kIgnitionSeconds = 1.05f;
	constexpr float kWashReach = 210;
	constexpr float kSampleSeconds = 0.075f;
	constexpr float kMaxSampleTravel = 200;

	inline float BoostRatio(float power, float boostPower, bool boost, float cap = 1.5f)
	{
		return boost && std::isfinite(power) && std::isfinite(boostPower) && power > .001f
			? Clamp(boostPower / power, 1, cap) : 1;
	}

	inline float Acceleration(float base, float ratio)
	{
		return base * (1 + 3 * (ratio - 1));
	}

	struct Input
	{
		float throttle = 0, brake = 0, steer = 0, speed = 0, climb = 0;
		float gap = 1000, verticalSpeed = 0, starting = 0, dodge = 0;
		float approachDistance = 10000;
		float obstacleLift = 0, repulse = 0;
		float forwardSpeed = 0, rightSpeed = 0, yawRate = 0;
		bool running = false, boost = false, support = false;
		bool parked = false, greetingAllowed = false;
		bool obstacleFx = false;
	};

	struct State
	{
		float spool = 0, boost = 0, heat = 0, phase = 0, flare = 0;
		float brake = 0, steer = 0, thrust = 0, wash = 0, landing = 0;
		float trail = 0, vent[2] = {}, away = 0, greeting = -1, greetingCooldown = 0;
		bool greetingArmed = false;
		float obstacleLift = 0, obstacleMemory = 0;
		float turnFlare[2] = {}, wake = 0, wakeRight = 0, wakeForward = 0, wakeWidth = 22;
		int turnSide = 0;
		bool running = false, boosting = false, supported = false;
	};

	struct Output
	{
		float outer[2] = {}, core[2] = {}, brake[2] = {};
		float heat = 0, wash = 0, boostGain = 0, catchJet = 0, dodge[2] = {};
		float trail = 0, welcome[2] = {};
		float liftJet = 0;
		float wake = 0, wakeRight = 0, wakeForward = 0, wakeWidth = 22;
		bool recognised = false;
		bool boostStart = false, caught = false;
	};

	inline float Smooth(float value, float target, float seconds, float dt)
	{
		return value + (target - value) * (1 - std::exp(-dt / seconds));
	}

	inline Output Update(State& s, const Input& in, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0 || dt > .2f
			|| !std::isfinite(in.throttle) || !std::isfinite(in.brake)
			|| !std::isfinite(in.steer) || !std::isfinite(in.speed)
			|| !std::isfinite(in.climb) || !std::isfinite(in.gap)
			|| !std::isfinite(in.verticalSpeed) || !std::isfinite(in.starting)
			|| !std::isfinite(in.dodge) || !std::isfinite(in.approachDistance)
			|| !std::isfinite(in.obstacleLift) || !std::isfinite(in.repulse)
			|| !std::isfinite(in.forwardSpeed) || !std::isfinite(in.rightSpeed)
			|| !std::isfinite(in.yawRate)) return {};
		Output out;
		float turnSpeed = in.running ? Clamp((in.speed - 2) / 10, 0, 1) : 0;
		int turnSide = in.steer > .65f ? 1 : in.steer < -.65f ? -1 : 0;
		if (!in.running || std::fabs(in.steer) < .25f) s.turnSide = 0;
		if (in.running && turnSide && turnSide != s.turnSide) {
			s.turnSide = turnSide;
			s.turnFlare[turnSide > 0 ? 0 : 1] = turnSpeed;
		}
		for (float& flare : s.turnFlare) flare = in.running ? flare * std::exp(-dt / .16f) : 0;
		if (in.running && in.obstacleFx) {
			float lift = Clamp(in.obstacleLift, 0, 1);
			s.obstacleLift = Smooth(s.obstacleLift, lift, lift > s.obstacleLift ? .08f : .2f, dt);
			s.obstacleMemory = lift > .01f ? 2.0f : HoverDynamics::Approach(s.obstacleMemory, 0, dt);
		}
		else { s.obstacleLift = 0; s.obstacleMemory = 0; }
		s.greetingCooldown = HoverDynamics::Approach(s.greetingCooldown, 0, dt);
		if (in.parked && !in.running && in.starting <= 0) {
			s.away = in.approachDistance > 420 ? s.away + dt : 0;
			if (s.away > 1.5f) s.greetingArmed = true;
			if (s.greetingArmed && in.greetingAllowed && in.approachDistance < 230 && s.greetingCooldown <= 0) {
				s.greeting = 0; s.greetingCooldown = 12; s.greetingArmed = false;
				out.recognised = true;
			}
			if (s.greeting >= 0) {
				for (unsigned side = 0; side < 2; ++side) {
					float phase = (s.greeting - side * .35f) / .45f;
					out.welcome[side] = phase > 0 && phase < 1 ? std::sin(phase * 3.14159265f) : 0;
				}
				s.greeting += dt;
				if (s.greeting >= .9f) s.greeting = -1;
			}
		}
		else { s.away = 0; s.greetingArmed = false; s.greeting = -1; }
		out.caught = in.running && !s.running;
		out.boostStart = in.running && in.boost && !s.boosting;
		if (out.caught) s.flare = 1;
		//flare while approaching hover height, before the vertical servo finishes its catch
		if (in.running && in.support && in.gap < 130 && in.verticalSpeed < -.5f)
			s.landing = Clamp(-in.verticalSpeed / 5 * Clamp((150 - in.gap) / 85, 0, 1), s.landing, 1);
		s.running = in.running;
		s.boosting = in.running && in.boost;
		s.supported = in.support;
		s.phase = std::fmod(s.phase + dt, 100);
		float crank = in.starting > 0 ? Clamp(1 - in.starting / kIgnitionSeconds, 0, 1) : 0;
		float target = in.running ? 1 : crank * .45f;
		s.spool = Smooth(s.spool, target, in.running ? .22f : in.starting > 0 ? .12f : .55f, dt);
		s.boost = Smooth(s.boost, s.boosting ? 1.0f : 0, s.boosting ? .08f : .2f, dt);
		s.brake = Smooth(s.brake, in.running ? Clamp(in.brake, 0, 1) : 0, .12f, dt);
		s.steer = Smooth(s.steer, in.running ? Clamp(in.steer, -1, 1) : 0, .07f, dt);
		float demand = in.running ? Clamp(std::fabs(in.throttle) + in.climb * .3f, 0, 1) : 0;
		float surge = Clamp(demand - s.thrust, 0, 1) * (1 - s.brake);
		s.thrust = Smooth(s.thrust, demand * (1 - .8f * s.brake), .14f, dt);
		s.heat = Smooth(s.heat, s.spool * (.2f + .5f * s.thrust + .3f * s.boost),
			in.running ? .5f : 3.5f, dt);
		float speedTrail = in.running ? Clamp((in.speed - 10) / 14, 0, 1) : 0;
		s.trail = Smooth(s.trail, speedTrail * (1 + .8f * s.boost), .18f, dt);
		out.trail = in.running ? s.trail : 0;
		float forward = Clamp(in.forwardSpeed, -100, 100), right = Clamp(in.rightSpeed, -100, 100);
		float travel = std::hypot(forward, right);
		float wakeSpeed = in.running ? Clamp((travel - 1) / 18, 0, 1) : 0;
		float turn = Clamp(Clamp(in.yawRate, -4, 4) * travel / 24, -1, 1);
		float reach = 40 + 40 * wakeSpeed + 15 * surge;
		float back = travel > 1 ? -forward / travel * reach : -40;
		float across = travel > 1 ? -right / travel * reach - 28 * turn : 0;
		s.wake = Smooth(s.wake, wakeSpeed, .12f, dt);
		s.wakeRight = Smooth(s.wakeRight, across, .12f, dt);
		s.wakeForward = Smooth(s.wakeForward, back, .12f, dt);
		s.wakeWidth = Smooth(s.wakeWidth, 22 + 14 * wakeSpeed + 16 * std::fabs(turn), .12f, dt);
		out.wake = in.running ? s.wake : 0;
		out.wakeRight = s.wakeRight; out.wakeForward = s.wakeForward; out.wakeWidth = s.wakeWidth;
		for (int side = 0; side < 2; ++side) {
			s.vent[side] = Smooth(s.vent[side], target, in.running ? .22f : side ? .85f : .42f, dt);
			float differential = (side ? -1 : 1) * s.steer * .23f;
			float flicker = 1 + .035f * std::sin(s.phase * 37 + side * 1.7f)
				+ .025f * std::sin(s.phase * 61 + side);
			out.outer[side] = s.vent[side] * (.35f + 1.25f * s.thrust + .9f * s.boost
				+ .5f * s.flare + .25f * s.obstacleLift + differential + .5f * s.turnFlare[side]) * flicker;
			out.core[side] = s.vent[side] * (.12f + 1.3f * s.thrust + 2.5f * s.boost
				+ .7f * s.flare + .4f * s.obstacleLift + differential + .8f * s.turnFlare[side]) * flicker;
			out.brake[side] = s.spool * s.brake * (.25f + .5f * Clamp(in.speed / 20, 0, 1));
			out.dodge[side] = in.running ? Clamp((side ? -1 : 1) * in.dodge, 0, 1) * 1.4f : 0;
			float cornerJet = .3f * turnSpeed * Clamp((side ? -1 : 1) * s.steer, 0, 1)
				+ s.turnFlare[side];
			out.dodge[side] = (std::max)(out.dodge[side], cornerJet);
			out.core[side] += out.welcome[side] * .35f;
		}
		out.liftJet = s.spool * s.obstacleLift * 1.4f;
		float glideCatch = Clamp(s.obstacleMemory, 0, 1);
		out.catchJet = in.running && in.support ? s.spool * s.landing * (1.5f + .5f * glideCatch) : 0;
		float proximity = in.support ? Clamp((kWashReach - in.gap) / (kWashReach - 45), 0, 1) : 0;
		float washTarget = s.spool * s.spool * proximity * (.4f + .3f * s.thrust
			+ .55f * s.boost + .4f * s.flare + .8f * s.landing
			+ .45f * s.obstacleLift + .35f * s.landing * glideCatch
			+ .45f * surge + .3f * std::fabs(turn) * wakeSpeed);
		s.wash = Smooth(s.wash, washTarget, washTarget > s.wash ? .1f : .25f, dt);
		float repulse = Clamp(in.repulse, 0, 1);
		for (int side = 0; side < 2; ++side) {
			out.outer[side] += repulse * 1.6f;
			out.core[side] += repulse * 2.2f;
			out.brake[side] = (std::max)(out.brake[side], repulse * 1.2f);
			out.dodge[side] = (std::max)(out.dodge[side], repulse * 1.4f);
		}
		out.catchJet = (std::max)(out.catchJet, repulse * 1.6f);
		out.wash = s.wash + repulse * 2.5f * proximity;
		out.heat = s.heat;
		out.boostGain = s.boost * s.spool;
		s.flare = HoverDynamics::Approach(s.flare, 0, dt / .6f);
		s.landing = HoverDynamics::Approach(s.landing, 0, dt / .45f);
		return out;
	}
}
