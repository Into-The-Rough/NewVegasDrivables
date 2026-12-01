#pragma once

#include "BonnetDamage.h"
#include <cmath>
#include <cstdint>
#include <cstring>

namespace Drivables::TravellingShots {
	//hkpworldraycastoutput as the all-hits collector stores it, 0x9c6919 reads the root, 0x9c6956 the keys
	constexpr std::uint32_t kHitStride = 0x60, kHitFraction = 0x10, kHitShapeKeys = 0x20, kHitShapeKeyCount = 8,
							kHitRootCollidable = 0x50;
	constexpr std::uint32_t kCollidableFilter = 0x1C, kLayerMask = 0x7F, kLayerBiped = 8;
	constexpr std::int32_t kNoShapeKey = -1;
	constexpr float kDegreesPerRadian = 57.2957795f;
	static_assert(kHitRootCollidable + sizeof(void*) <= kHitStride);

	enum class Route {
		Native,
		Pass,
		Hull,
		Occupant,
	};

	struct ShotLine {
		float origin[3] = {};
		float direction[3] = {};
		float contact[3] = {};
		float contactDistance = 0;
		float length = 0;
		float motionAngle = -1;

		float ContactFraction() const { return contactDistance / length; }
	};

	inline float MotionAngle(const float* direction, const float* motion)
	{
		float length2 = 0, dot = 0;
		for (unsigned a = 0; a < 3; a++) {
			length2 += motion[a] * motion[a];
			dot += direction[a] * motion[a];
		}
		if (!std::isfinite(length2) || !std::isfinite(dot) || length2 <= 0.0001f) return -1;
		const float cosine = std::fmax(-1.0f, std::fmin(1.0f, dot / std::sqrt(length2)));
		return std::acos(cosine) * kDegreesPerRadian;
	}

	inline bool MakeShotLine(const float* position, const float* contact, const float* motion, float hullRadius,
		ShotLine& line)
	{
		if (!std::isfinite(hullRadius) || hullRadius <= 0) return false;
		BonnetDamage::ShotRay ray;
		if (!BonnetDamage::MakeShotRay(position, contact, motion, ray)) return false;
		float along = 0;
		for (unsigned a = 0; a < 3; a++) along += (contact[a] - ray.origin[a]) * ray.direction[a];
		const float length = along + 2.0f * hullRadius;
		if (!std::isfinite(along) || !(along > 0) || !std::isfinite(length)) return false;
		for (unsigned a = 0; a < 3; a++) {
			line.origin[a] = ray.origin[a];
			line.direction[a] = ray.direction[a];
			line.contact[a] = ray.origin[a] + ray.direction[a] * along;
		}
		line.contactDistance = along;
		line.length = length;
		line.motionAngle = MotionAngle(ray.direction, motion);
		return true;
	}

	inline void LinePoint(const ShotLine& line, float distance, float* point)
	{
		for (unsigned a = 0; a < 3; a++) point[a] = line.origin[a] + line.direction[a] * distance;
	}

	inline Route Decide(bool mainThread, bool isHull, bool ownVehicle, bool budgetExceeded, bool solid, bool bone)
	{
		if (!mainThread || !isHull) return Route::Native;
		if (ownVehicle) return Route::Pass;
		if (budgetExceeded || solid || !bone) return Route::Hull;
		return Route::Occupant;
	}

	inline float HitFraction(const std::uint8_t* hit)
	{
		float fraction;
		std::memcpy(&fraction, hit + kHitFraction, sizeof(fraction));
		return fraction;
	}

	inline const std::uint8_t* HitRoot(const std::uint8_t* hit)
	{
		const std::uint8_t* root;
		std::memcpy(&root, hit + kHitRootCollidable, sizeof(root));
		return root;
	}

	//0x9c6938 keeps the last key before the first empty one
	inline std::int32_t LastShapeKey(const std::uint8_t* hit)
	{
		std::int32_t key = kNoShapeKey;
		for (std::uint32_t i = 0; i < kHitShapeKeyCount; i++) {
			std::int32_t next;
			std::memcpy(&next, hit + kHitShapeKeys + i * sizeof(next), sizeof(next));
			if (next == kNoShapeKey) break;
			key = next;
		}
		return key;
	}

	template<class OwnerID>
	const std::uint8_t* NearestBoneHit(const std::uint8_t* data, std::int32_t count, std::uint32_t refID,
		float afterFraction, OwnerID ownerID)
	{
		const std::uint8_t* nearest = nullptr;
		float nearestFraction = INFINITY;
		for (std::int32_t i = 0; data && refID && i < count; i++) {
			const std::uint8_t* hit = data + kHitStride * i;
			const float fraction = HitFraction(hit);
			const std::uint8_t* root = HitRoot(hit);
			if (!root || !(fraction > afterFraction) || !(fraction < nearestFraction)) continue;
			std::uint32_t filter;
			std::memcpy(&filter, root + kCollidableFilter, sizeof(filter));
			if ((filter & kLayerMask) != kLayerBiped || ownerID(root) != refID) continue;
			nearest = hit;
			nearestFraction = fraction;
		}
		return nearest;
	}

	//a compound body reports one contact per piece: the one past a fraction that lies nearest another along the ray
	template<class OwnerID>
	float NearestOwnedFraction(const std::uint8_t* data, std::int32_t count, std::uint32_t refID,
		float afterFraction, float nearFraction, OwnerID ownerID)
	{
		float nearest = INFINITY, gap = INFINITY;
		for (std::int32_t i = 0; data && refID && i < count; i++) {
			const std::uint8_t* hit = data + kHitStride * i;
			const float fraction = HitFraction(hit);
			const std::uint8_t* root = HitRoot(hit);
			if (!root || !(fraction > afterFraction) || !(std::fabs(fraction - nearFraction) < gap)) continue;
			if (ownerID(root) != refID) continue;
			nearest = fraction;
			gap = std::fabs(fraction - nearFraction);
		}
		return nearest;
	}
}
