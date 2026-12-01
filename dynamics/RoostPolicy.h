#pragma once
#include <cmath>

//a spinning rear tyre on loose ground throws a fan of clods and dust behind the bike, the
//spray follows wheel slip and throttle, and anyone standing in the fan gets peppered
namespace Drivables::RoostPolicy {
	constexpr float kSlipStart = 0.12f; //rear slip ratio where the tyre begins to dig
	constexpr float kSlipFull = 0.55f; //slip ratio for the full fan
	constexpr float kClodRate = 90.0f; //clod births per second at full
	constexpr float kDustRate = 45.0f; //dust births per second at full
	constexpr float kRiseRate = 8.0f; //1/s the spray builds
	constexpr float kFallRate = 4.0f; //1/s the spray dies
	constexpr float kReach = 420.0f; //units behind the rear contact the fan reaches
	constexpr float kNear = 20.0f; //units behind the contact before the fan counts
	constexpr float kConeTan = 0.47f; //half width per unit of distance, 25 degrees
	constexpr float kConeBase = 40.0f; //half width at the contact
	constexpr float kHeight = 150.0f; //units above or below the contact the fan covers
	constexpr float kPushForce = 0.6f; //base push before the actor's own weighting
	constexpr float kPepperStrength = 0.5f; //spray strength from which actors are peppered
	constexpr float kPepperInterval = 0.5f; //s between actor scans
	constexpr float kPepperCooldown = 2.5f; //s before the same actor is peppered again
	constexpr unsigned kPepperMax = 2; //pushes per scan

	inline float Unit(float x) { return !(x > 0) ? 0 : x > 1 ? 1
															 : x; }

	inline float Target(float slipRatio, float throttle, bool loose, bool grounded)
	{
		if (!loose || !grounded || !std::isfinite(slipRatio)) return 0;
		float slip = Unit((slipRatio - kSlipStart) / (kSlipFull - kSlipStart));
		return slip * (0.4f + 0.6f * Unit(throttle));
	}

	inline float Follow(float strength, float target, float dt)
	{
		if (!(dt > 0)) return strength;
		float rate = target > strength ? kRiseRate : kFallRate;
		float step = rate * dt;
		if (std::fabs(target - strength) <= step) return target;
		return strength + (target > strength ? step : -step);
	}

	inline float Clods(float strength, float scale) { return kClodRate * Unit(strength) * scale; }

	inline float Dust(float strength, float scale) { return kDustRate * Unit(strength) * scale; }

	//along is the distance behind the rear contact, lateral the offset across the fan
	inline bool InSpray(float along, float lateral, float height)
	{
		return along > kNear && along < kReach && std::fabs(height) < kHeight
			&& std::fabs(lateral) < kConeBase + along * kConeTan;
	}

	inline float PushAt(float along, float strength)
	{
		return kPushForce * Unit(strength) * (1.0f - 0.5f * Unit(along / kReach));
	}
}
