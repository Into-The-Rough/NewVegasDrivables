#pragma once

#include <cmath>
#include "BumperProfiles.h"
#include "../dynamics/BumperContact.h"

namespace Drivables::BumperDamage
{
	constexpr float kLooseFraction = .35f;
	constexpr float kSafeCrashSpeed = 5.0f;
	constexpr float kCrashDamagePerSpeed = 12.0f;
	constexpr float kLateralContactPadding = 24.0f;
	constexpr unsigned kCrashCooldownMs = 750;
	constexpr float kSeparationSpeed = 320.0f;
	constexpr float kLiftSpeed = 140.0f;
	constexpr float kTumbleSpeed = 2.5f;
	constexpr float kRollSpeed = .7f;

	inline unsigned Stage(float damage, float health)
	{
		return damage >= health ? 2 : damage >= health * kLooseFraction ? 1 : 0;
	}

	inline float Add(float damage, float hit, float health)
	{
		if (!std::isfinite(hit) || hit <= 0) return damage;
		return hit >= health - damage ? health : damage + hit;
	}

	inline float CrashDamage(float speed)
	{
		return std::isfinite(speed) && speed > kSafeCrashSpeed ? (speed - kSafeCrashSpeed) * kCrashDamagePerSpeed : 0;
	}

	inline bool NearContact(const BumperProfiles::Part& part, const float* local, unsigned side)
	{
		for (unsigned i = 0; i < 3; ++i) if (!std::isfinite(local[i])) return false;
		if (part.fixedTrim) {
			for (unsigned i = 0; i < 3; ++i)
				if (local[i] < part.minimum[i] - part.contactInset
					|| local[i] > part.maximum[i] + part.contactInset) return false;
			return true;
		}
		//allow the outer collision shell, but never trace through the cabin to the other end
		return (side ? local[0] <= part.maximum[0] + part.contactInset : local[0] >= part.minimum[0] - part.contactInset)
			&& local[1] >= part.minimum[1] - kLateralContactPadding && local[1] <= part.maximum[1] + kLateralContactPadding
			&& local[2] >= part.minimum[2] - 24 && local[2] <= part.maximum[2] + 16;
	}

	inline bool CrashContact(const BumperProfiles::Part& part, const float* local,
		const float* outward, unsigned side, const BumperContact::Overlap* overlap = nullptr)
	{
		for (unsigned i = 0; i < 3; ++i)
			if (!std::isfinite(outward[i]) || !std::isfinite(local[i])) return false;
		float length = std::sqrt(outward[0]*outward[0] + outward[1]*outward[1] + outward[2]*outward[2]);
		if (length < .9f || length > 1.1f || std::fabs(outward[2]) > .65f) return false;
		if (part.fixedTrim) return NearContact(part, local, side)
			&& outward[0] * (side ? -1 : 1) >= .55f;
		if (outward[0] * (side ? -1 : 1) < .55f
			|| local[0] < part.minimum[0] - (side ? 24 : part.contactInset)
			|| local[0] > part.maximum[0] + (side ? part.contactInset : 24)
			|| local[1] < part.minimum[1] - kLateralContactPadding || local[1] > part.maximum[1] + kLateralContactPadding) return false;
		if (!overlap || !overlap->valid) return NearContact(part, local, side)
			&& local[0] >= part.minimum[0] - 24 && local[0] <= part.maximum[0] + 24;
		//a convex nose can choose its upper corner; the other car must still span the bumper itself
		for (unsigned i = 0; i < 3; ++i) {
			float pad = i == 2 ? 8.0f : 24.0f;
			if (!std::isfinite(overlap->minimum[i]) || !std::isfinite(overlap->maximum[i])
				|| overlap->minimum[i] > overlap->maximum[i]
				|| overlap->maximum[i] < part.minimum[i] - pad
				|| overlap->minimum[i] > part.maximum[i] + pad) return false;
		}
		return std::isfinite(overlap->height[1]) && local[2] >= part.minimum[2] - 24
			&& local[2] <= overlap->height[1] + 16;
	}
}
