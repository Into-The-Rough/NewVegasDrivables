#pragma once

#include <cmath>
#include <cstdint>

namespace TyreHitSelection
{
	struct Geometry
	{
		float forward = 0;
		float side = 0;
		float height = 0;
		float frontDistance = 0;
		float rearDistance = 0;
		float rearDistance2 = 0;
		float halfTrack = 0;
		float frontRadius = 0;
		float rearRadius = 0;
		std::uint8_t poppedMask = 0;
	};

	struct Ray
	{
		float originForward = 0;
		float originSide = 0;
		float originHeight = 0;
		float directionForward = 0;
		float directionSide = 0;
		float directionHeight = 0;
	};

	inline int Select(const Geometry& g)
	{
		if (!std::isfinite(g.forward) || !std::isfinite(g.side)
			|| !std::isfinite(g.height) || !std::isfinite(g.frontDistance)
			|| !std::isfinite(g.rearDistance) || !std::isfinite(g.rearDistance2)
			|| !std::isfinite(g.halfTrack)
			|| !std::isfinite(g.frontRadius) || !std::isfinite(g.rearRadius)
			|| g.frontDistance <= 0 || g.rearDistance <= 0
			|| g.rearDistance2 < 0 || g.halfTrack < 0
			|| g.frontRadius <= 0 || g.rearRadius <= 0)
			return -1;

		constexpr float kHitPad = 4.0f;
		constexpr float kSideFaceFraction = 0.65f;
		constexpr float kSideDepthPad = 8.0f;
		bool singleTrack = g.halfTrack <= 10.0f;
		int sideOffset = 0;
		if (!singleTrack) {
			float sideDistance = std::fabs(g.side);
			float largestRadius = g.frontRadius > g.rearRadius
				? g.frontRadius : g.rearRadius;
			if (sideDistance < g.halfTrack * kSideFaceFraction
				|| std::fabs(sideDistance - g.halfTrack)
					> largestRadius + kSideDepthPad)
				return -1;
			sideOffset = g.side < 0 ? 1 : 0;
		}

		int best = -1;
		float bestDistance = 2.0f;
		auto consider = [&](int wheel, float centre, float radius) {
			if (g.poppedMask & (1 << wheel)) return;
			float reach = radius + kHitPad;
			float dx = g.forward - centre;
			float dz = g.height - radius;
			float distance = (dx * dx + dz * dz) / (reach * reach);
			if (distance <= 1.0f && distance < bestDistance) {
				bestDistance = distance;
				best = wheel;
			}
		};
		consider(sideOffset, g.frontDistance, g.frontRadius);
		consider(2 + sideOffset, -g.rearDistance, g.rearRadius);
		if (g.rearDistance2 > 0)
			consider(4 + sideOffset, -g.rearDistance2, g.rearRadius);
		return best;
	}

	inline int SelectRay(const Geometry& g, const Ray& ray)
	{
		if (!std::isfinite(ray.originForward) || !std::isfinite(ray.originSide)
			|| !std::isfinite(ray.originHeight)
			|| !std::isfinite(ray.directionForward)
			|| !std::isfinite(ray.directionSide)
			|| !std::isfinite(ray.directionHeight)
			|| !std::isfinite(g.frontDistance) || !std::isfinite(g.rearDistance)
			|| !std::isfinite(g.rearDistance2) || !std::isfinite(g.halfTrack)
			|| !std::isfinite(g.frontRadius) || !std::isfinite(g.rearRadius)
			|| g.frontDistance <= 0 || g.rearDistance <= 0
			|| g.rearDistance2 < 0 || g.halfTrack < 0
			|| g.frontRadius <= 0 || g.rearRadius <= 0)
			return -1;

		float length2 = ray.directionForward * ray.directionForward
			+ ray.directionSide * ray.directionSide
			+ ray.directionHeight * ray.directionHeight;
		if (length2 < 0.000001f) return -1;
		float inverseLength = 1.0f / std::sqrt(length2);
		float directionForward = ray.directionForward * inverseLength;
		float directionSide = ray.directionSide * inverseLength;
		float directionHeight = ray.directionHeight * inverseLength;
		bool singleTrack = g.halfTrack <= 10.0f;
		bool sideView = !singleTrack
			&& std::fabs(ray.originSide) > g.halfTrack * 0.25f;
		constexpr float kHitPad = 4.0f;
		int best = -1;
		float bestIntersection = 1.0e30f;
		auto consider = [&](int wheel, float forward, float side, float height,
			float radius) {
			if (g.poppedMask & (1 << wheel)) return;
			if (sideView && side * ray.originSide < 0) return;
			float x = forward - ray.originForward;
			float y = side - ray.originSide;
			float z = height - ray.originHeight;
			float along = x * directionForward + y * directionSide
				+ z * directionHeight;
			if (along <= 0) return;
			float distance2 = x * x + y * y + z * z - along * along;
			float reach = radius + kHitPad;
			if (distance2 > reach * reach) return;
			float intersection = along - std::sqrt(reach * reach
				- (distance2 > 0 ? distance2 : 0));
			if (intersection < bestIntersection) {
				bestIntersection = intersection;
				best = wheel;
			}
		};
		float left = singleTrack ? 0 : g.halfTrack;
		float right = singleTrack ? 0 : -g.halfTrack;
		consider(0, g.frontDistance, left, g.frontRadius, g.frontRadius);
		if (!singleTrack)
			consider(1, g.frontDistance, right, g.frontRadius, g.frontRadius);
		consider(2, -g.rearDistance, left, g.rearRadius, g.rearRadius);
		if (!singleTrack)
			consider(3, -g.rearDistance, right, g.rearRadius, g.rearRadius);
		if (g.rearDistance2 > 0) {
			consider(4, -g.rearDistance2, left, g.rearRadius, g.rearRadius);
			if (!singleTrack)
				consider(5, -g.rearDistance2, right, g.rearRadius, g.rearRadius);
		}
		return best;
	}
}
