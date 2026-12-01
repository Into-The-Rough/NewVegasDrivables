#pragma once

#include "DynamicsCore.h"

namespace LandingDamage
{
	constexpr float kSafeSpeed = 10.0f;
	constexpr float kWreckSpeed = 28.0f;
	constexpr float kReferenceCrashMultiplier = 0.03f;
	constexpr float kImpactWindow = 0.20f;
	constexpr float kMinimumSpeedLoss = 2.0f;
	constexpr float kSpeedLossFraction = 0.15f;
	constexpr float kRearmGroundTime = 0.75f;

	struct State
	{
		float peak = 0;
		float previousDescent = 0;
		float impactTime = 0;
		float impactPeak = 0;
		float charged = 0;
		float groundTime = 0;
		bool active = false;
		bool contact = false;
	};

	inline float Advance(State& state, DrivingDynamics::LandingContactEvent event,
		float verticalSpeed, bool enabled, float dt, bool supported)
	{
		using namespace DrivingDynamics;
		if (!enabled || !Finite(dt) || dt <= 0 || dt > 0.25f) {
			state = State();
			return 0;
		}
		if (!Finite(verticalSpeed)) {
			state.previousDescent = state.impactPeak = state.impactTime = 0;
			return 0;
		}
		float descent = verticalSpeed < 0 ? -verticalSpeed : 0;
		if (event == kLandingContactTakeoff) {
			//a brief settled contact can be just another bounce in the same crash
			float charged = state.charged;
			state = State();
			state.charged = charged;
			state.active = true;
		}
		if (!state.active) {
			state.groundTime = supported ? state.groundTime + dt : 0;
			if (state.groundTime >= kRearmGroundTime) state = State();
			return 0;
		}
		if (event == kLandingContactCandidate) {
			state.contact = true;
			state.impactTime = kImpactWindow;
			state.impactPeak = std::fmax(descent, state.previousDescent);
		}
		else if (event == kLandingContactAbort) state.contact = false;
		if (state.contact || event == kLandingContactCommit) {
			//the solver may already have arrested this frame's descent at contact
			float contact = std::fmax(descent, state.previousDescent);
			state.peak = std::fmax(state.peak, contact);
			if (state.impactTime > 0) state.impactPeak = std::fmax(state.impactPeak, contact);
		}
		state.previousDescent = descent;
		float peak = 0;
		if (state.impactTime > 0) {
			float loss = std::fmax(kMinimumSpeedLoss, state.impactPeak * kSpeedLossFraction);
			//the contact may disappear on the first rebound frame; the arrested descent still counts
			if (state.impactPeak - descent >= loss) peak = state.impactPeak;
			state.impactTime = std::fmax(0.0f, state.impactTime - dt);
		}
		if (event == kLandingContactCommit) {
			peak = std::fmax(peak, state.peak);
			float charged = state.charged;
			state = State();
			state.charged = charged;
		}
		return peak;
	}

	struct Curve
	{
		float safe = kSafeSpeed;
		float wreck = kWreckSpeed;
	};

	inline float Fraction(float speed, const Curve& curve)
	{
		if (!std::isfinite(speed) || speed <= curve.safe) return 0;
		if (speed >= curve.wreck) return 1;
		return (speed * speed - curve.safe * curve.safe)
			/ (curve.wreck * curve.wreck - curve.safe * curve.safe);
	}

	inline float Fraction(float speed) { return Fraction(speed, Curve()); }

	inline float Amount(float speed, float baseHealth, float multiplier, const Curve& curve = Curve())
	{
		if (!std::isfinite(baseHealth) || baseHealth <= 0
			|| !std::isfinite(multiplier) || multiplier <= 0) return 0;
		float amount = Fraction(speed, curve) * baseHealth * (multiplier / kReferenceCrashMultiplier);
		return std::isfinite(amount) ? amount : 0;
	}

	inline float Authorize(State& state, float requested)
	{
		if (!std::isfinite(requested) || requested <= state.charged) return 0;
		float amount = requested - state.charged;
		state.charged = requested;
		return amount;
	}

	//share of the way from safe to wreck at which a landing also breaks glass, lamps and panels
	constexpr float kBodyFraction = 0.35f;

	struct Result
	{
		bool scaled = false;
		float speed = 0;
		float amount = 0;
		float fraction = 0;
	};
}
