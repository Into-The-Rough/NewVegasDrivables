#pragma once
#include <cmath>
#include <cstdint>
#include "BicycleCoast.h"

namespace BicycleLife
{
	constexpr float kTau = 6.283185307f;
	constexpr float kGlanceDuration = 2.8f;
	struct Response {
		float previousSpeed = 0, previousVertical = 0;
		float braking = 0, impact = 0, bump = 0;
		bool sampled = false;
	};
	struct State
	{
		Response response;
		BicycleCoast::State coast;
		float effort = 0, breath = 0, balancePhase = 0, balancePhase2 = 0, balance = 0;
		float chest = 0, sway = 0, head = 0;
		float press = 0, weight = 0, lookTime = 0, lookSide = 1;
		float look = 0, headRoll = 0, elbowL = 0, elbowR = 0;
		std::uint32_t random = 0;
		bool exhale = false;
	};
	struct Input
	{
		float dt = 0, speed = 0, throttle = 0, cadence = 0, crank = 0;
		float roll = 0, steer = 0, footDown = 0;
		float brake = 0, vertical = 0;
		bool sprint = false, grounded = false, ownsPose = false;
		bool roadContact = false;
		std::uint32_t identity = 0;
	};
	inline float Unit(float value) { return value < 0 ? 0 : value > 1 ? 1 : value; }
	inline float Variation(State& s)
	{
		s.random ^= s.random << 13;
		s.random ^= s.random >> 17;
		s.random ^= s.random << 5;
		return (s.random >> 8) / 16777216.0f;
	}
	inline float Ease(float value)
	{
		float t = Unit(value);
		return t * t * (3 - 2 * t);
	}
	inline void StepResponse(Response& s, const Input& in)
	{
		if (!in.ownsPose || !std::isfinite(in.dt) || in.dt <= 0 || in.dt > .1f
			|| !std::isfinite(in.speed) || !std::isfinite(in.vertical) || !std::isfinite(in.brake)) {
			s = Response();
			return;
		}
		bool contact = in.grounded && in.roadContact;
		float braking = 0;
		s.impact *= std::exp(-in.dt / .22f);
		if (contact && s.sampled) {
			float slowing = s.previousSpeed - in.speed;
			float rise = in.vertical - s.previousVertical;
			if (std::fabs(slowing) <= 3 && std::fabs(rise) <= 4) {
				if (s.previousSpeed > .2f)
					braking = Unit(slowing / (in.dt * 6)) * Unit(in.brake);
				float rolling = Unit((std::fabs(in.speed) - .3f) / 1.5f);
				s.impact = Unit(s.impact + Unit(rise - .8f * in.dt) * rolling);
			}
		}
		s.previousSpeed = in.speed;
		s.previousVertical = in.vertical;
		s.sampled = contact;
		s.braking += (braking - s.braking) * (1 - std::exp(-in.dt / (braking > s.braking ? .12f : .38f)));
		s.bump += (s.impact - s.bump) * (1 - std::exp(-in.dt / .08f));
	}
	inline void Step(State& s, const Input& in)
	{
		s.exhale = false;
		StepResponse(s.response, in);
		bool coasting = in.grounded && in.roadContact && !in.sprint
			&& in.speed > 1.5f && in.speed < 12 && in.throttle >= 0 && in.throttle < .04f
			&& in.cadence >= 0 && in.cadence < 1 && in.brake >= 0 && in.brake < .02f
			&& std::fabs(in.steer) < .18f && std::fabs(in.roll) < .15f
			&& std::fabs(in.vertical) < .8f && in.footDown >= 0 && in.footDown < .02f
			&& s.response.braking < .1f && s.response.bump < .15f;
		BicycleCoast::Step(s.coast, in.dt, coasting, in.ownsPose, in.identity);
		if (!std::isfinite(in.dt) || in.dt <= 0 || in.dt > .1f) return;
		if (!s.random) {
			s.random = in.identity ? in.identity : 1;
			s.breath = Variation(s) * kTau;
			s.balancePhase = Variation(s) * kTau;
			s.balancePhase2 = Variation(s) * kTau;
			s.lookTime = -4 - 6 * Variation(s);
			s.lookSide = Variation(s) < .5f ? -1.0f : 1.0f;
		}
		float load = in.grounded
			? Unit(in.throttle) * Unit(in.cadence / 90.0f) * (in.sprint ? 1.0f : .45f) : 0;
		s.effort += (load - s.effort) * (1 - std::exp(-in.dt / (load > s.effort ? 6.0f : 12.0f)));
		float period = 4.6f - 2.1f * s.effort;
		s.breath += in.dt * kTau / period;
		if (s.breath >= kTau) {
			s.breath -= kTau;
			s.exhale = s.effort > .25f;
		}
		s.balancePhase = std::fmod(s.balancePhase + in.dt * 2.1f, kTau);
		s.balancePhase2 = std::fmod(s.balancePhase2 + in.dt * 3.7f, kTau);
		float lowSpeed = Unit(1 - std::fabs(in.speed) / 3.5f);
		float rolling = Unit(std::fabs(in.speed) / .6f);
		float recover = in.grounded && in.ownsPose ? 1.0f : 0;
		float target = recover * lowSpeed * (1 - Unit(in.footDown))
			* (-.16f * in.roll + .012f * in.steer
				+ rolling * .018f * (std::sin(s.balancePhase) + .35f * std::sin(s.balancePhase2)));
		s.balance += (target - s.balance) * (1 - std::exp(-in.dt * 5.0f));
		float drive = in.grounded ? Unit(in.throttle) * Unit(in.cadence / 60.0f) : 0;
		s.press += (drive - s.press) * (1 - std::exp(-in.dt / (drive > s.press ? .35f : .8f)));
		if (!in.ownsPose) {
			s.weight = s.chest = s.sway = s.head = s.look = s.headRoll = s.elbowL = s.elbowR = 0;
			if (s.lookTime > -3) s.lookTime = -3;
			return;
		}
		s.weight += (recover - s.weight) * (1 - std::exp(-in.dt * 5));
		if (in.grounded) s.lookTime += in.dt;
		else if (s.lookTime > -3) s.lookTime = -3;
		if (s.lookTime >= kGlanceDuration) {
			s.lookTime -= kGlanceDuration + 8 + 8 * Variation(s);
			s.lookSide = Variation(s) < .5f ? -1.0f : 1.0f;
		}
		float glance = Ease(s.lookTime / .9f) * Ease((kGlanceDuration - s.lookTime) / 1.1f);
		float attention = .14f * s.lookSide * glance * (1 - .7f * Unit(std::fabs(in.steer))) * (1 - .5f * s.press);
		s.look += (s.weight * (attention + .035f * in.steer) - s.look) * (1 - std::exp(-in.dt / .22f));
		float reaction = s.weight * (.012f * s.response.braking + .014f * s.response.bump);
		s.chest = s.weight * ((.006f + .010f * s.effort) * std::cos(s.breath) - .02f * s.press) - reaction;
		s.sway = s.weight * (s.balance + recover * Unit(in.throttle) * .012f * s.effort * std::sin(in.crank));
		s.head = -.5f * s.chest - s.weight * .012f * glance + .35f * reaction;
		s.headRoll = -.35f * s.sway + s.weight * .005f * std::sin(s.balancePhase2);
		float pedal = .35f * s.press * std::sin(in.crank);
		float brace = -.65f * s.response.braking + 1.1f * s.response.bump;
		s.elbowL = s.weight * (.65f * std::cos(s.breath) + pedal + brace);
		s.elbowR = s.weight * (.65f * std::cos(s.breath + .35f) - pedal + brace);
		const auto& gesture = s.coast.pose;
		s.chest += s.weight * gesture.chest;
		s.sway += s.weight * gesture.roll;
		s.head -= s.weight * gesture.chest;
		s.headRoll -= s.weight * gesture.roll;
		s.elbowL += s.weight * gesture.left;
		s.elbowR += s.weight * gesture.right;
	}
}
