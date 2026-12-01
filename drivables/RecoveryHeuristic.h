#pragma once

#include <cmath>

namespace Drivables::RecoveryHeuristic
{
	enum RaisedFloorReject
	{
		kRaisedFloorAccepted,
		kRaisedFloorInvalid,
		kRaisedFloorNotRaised,
		kRaisedFloorNormal,
		kRaisedFloorSpread
	};

	struct RaisedFloorDecision
	{
		RaisedFloorReject result = kRaisedFloorInvalid;
		float minimumOffset = 0;
		float maximumOffset = 0;
		float minimumNormal = 0;
		int sample = -1;

		bool Accepted() const { return result == kRaisedFloorAccepted; }
	};

	inline bool FloorAgrees(float expected, float hit, float tolerance)
	{
		return std::fabs(hit - expected) <= tolerance;
	}

	//the engine has no collision-to-datum coherence policy; absolute-height
	//consensus also rejects valid sloped footprints
	inline RaisedFloorDecision ResolveRaisedFloor(const float* expected,
		const float* collision, const float* normalZ, const bool* hit,
		float floorTolerance, float maximumOffsetSpread, float minimumNormal)
	{
		RaisedFloorDecision decision;
		if (!expected || !collision || !normalZ || !hit
			|| !std::isfinite(floorTolerance) || floorTolerance < 0
			|| !std::isfinite(maximumOffsetSpread) || maximumOffsetSpread < 0
			|| !std::isfinite(minimumNormal))
			return decision;
		int invalidSample = -1, floorSample = -1, normalSample = -1;
		bool measured = false;
		for (int i = 0; i < 5; i++) {
			if (!hit[i] || !std::isfinite(expected[i])
				|| !std::isfinite(collision[i]) || !std::isfinite(normalZ[i])) {
				if (invalidSample < 0) invalidSample = i;
				continue;
			}
			float offset = collision[i] - expected[i];
			if (offset <= floorTolerance && floorSample < 0) floorSample = i;
			if (normalZ[i] < minimumNormal && normalSample < 0) normalSample = i;
			if (!measured) {
				decision.minimumOffset = decision.maximumOffset = offset;
				decision.minimumNormal = normalZ[i];
				measured = true;
			}
			else {
				if (offset < decision.minimumOffset) decision.minimumOffset = offset;
				if (offset > decision.maximumOffset) decision.maximumOffset = offset;
				if (normalZ[i] < decision.minimumNormal) decision.minimumNormal = normalZ[i];
			}
		}
		if (invalidSample >= 0) {
			decision.sample = invalidSample;
			return decision;
		}
		if (floorSample >= 0) {
			decision.result = kRaisedFloorNotRaised;
			decision.sample = floorSample;
			return decision;
		}
		if (normalSample >= 0) {
			decision.result = kRaisedFloorNormal;
			decision.sample = normalSample;
			return decision;
		}
		if (decision.maximumOffset - decision.minimumOffset > maximumOffsetSpread) {
			decision.result = kRaisedFloorSpread;
			return decision;
		}
		decision.result = kRaisedFloorAccepted;
		return decision;
	}

	inline bool RouteStepAllowed(float previousZ, float currentZ,
		float horizontalDistance, float maximumGrade)
	{
		return horizontalDistance > 0
			&& std::fabs(currentZ - previousZ) <= horizontalDistance * maximumGrade;
	}

	inline float SweptHalfWidth(float routeX, float routeY,
		float forwardX, float forwardY, float rightX, float rightY,
		float halfLength, float halfTrack, float margin)
	{
		float perpendicularX = -routeY;
		float perpendicularY = routeX;
		return std::fabs(perpendicularX * forwardX + perpendicularY * forwardY) * halfLength
			+ std::fabs(perpendicularX * rightX + perpendicularY * rightY) * halfTrack
			+ margin;
	}

	inline float AlongRouteExtent(float routeX, float routeY,
		float forwardX, float forwardY, float rightX, float rightY,
		float halfLength, float halfTrack, float margin)
	{
		return std::fabs(routeX * forwardX + routeY * forwardY) * halfLength
			+ std::fabs(routeX * rightX + routeY * rightY) * halfTrack
			+ margin;
	}
}
