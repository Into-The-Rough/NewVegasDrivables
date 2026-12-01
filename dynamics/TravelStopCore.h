#pragma once

#include <cmath>

namespace TravelStopCore
{
	//steepest probe plane a wheel stands on, steeper planes read as level ground
	constexpr float kMinNormalZ = 0.55f;
	constexpr int kPasses = 8;
	//share of the wheel radius a tyre rolls up past full travel, a taller step is left to the hull
	constexpr float kClimbShare = 0.5f;

	inline bool Climbable(float gap, float wheelRadius)
	{
		return std::isfinite(gap) && gap >= -kClimbShare * (wheelRadius > 0 ? wheelRadius : 0);
	}

	//shortest spring travel a stop allows, game units
	constexpr float kMinTravel = 3.5f;

	inline float StopTravel(float travel)
	{
		return travel < kMinTravel ? kMinTravel : travel;
	}

	struct Plane
	{
		float gx = 0, gy = 0;
		bool valid = false;
	};

	//least squares ground gradient through four probe hits, all in one unit
	inline Plane FitPlane(const float x[4], const float y[4], const float z[4])
	{
		Plane plane;
		float mx = 0, my = 0, mz = 0;
		for (int i = 0; i < 4; i++) {
			if (!std::isfinite(x[i]) || !std::isfinite(y[i]) || !std::isfinite(z[i])) return plane;
			mx += x[i] * 0.25f; my += y[i] * 0.25f; mz += z[i] * 0.25f;
		}
		float sxx = 0, sxy = 0, syy = 0, sxz = 0, syz = 0;
		for (int i = 0; i < 4; i++) {
			float dx = x[i] - mx, dy = y[i] - my, dz = z[i] - mz;
			sxx += dx * dx; sxy += dx * dy; syy += dy * dy;
			sxz += dx * dz; syz += dy * dz;
		}
		float det = sxx * syy - sxy * sxy;
		if (!(det > 1.0e-6f * (sxx + syy) * (sxx + syy))) return plane;
		plane.gx = (sxz * syy - syz * sxy) / det;
		plane.gy = (syz * sxx - sxz * sxy) / det;
		float normalZ = 1.0f / std::sqrt(1.0f + plane.gx * plane.gx + plane.gy * plane.gy);
		plane.valid = std::isfinite(normalZ) && normalZ >= kMinNormalZ;
		if (!plane.valid) plane.gx = plane.gy = 0;
		return plane;
	}

	//unit ground normal, returns the length of the vertical-gap normal so gap / length is the normal gap
	inline float Normal(const Plane& plane, float out[3])
	{
		float length = std::sqrt(1.0f + plane.gx * plane.gx + plane.gy * plane.gy);
		out[0] = -plane.gx / length;
		out[1] = -plane.gy / length;
		out[2] = 1.0f / length;
		return length;
	}

	//closing speed the corner may keep this step, gap is the distance left to full travel
	inline float AllowedApproach(float gap, float dt)
	{
		return std::isfinite(gap) && gap > 0 && dt > 0 ? gap / dt : 0;
	}

	//a corner already past its stop is eased back out at no more than recovery
	inline float RecoveringApproach(float gap, float dt, float recovery)
	{
		if (!std::isfinite(gap) || !(dt > 0)) return 0;
		if (gap >= 0) return gap / dt;
		float back = -gap / dt;
		return -(back < recovery ? back : recovery);
	}

	//a surface curving into a stop, or a steady push, closes on it within the step after the
	//solve. a stop remembers the gap its solved velocity predicted and leaves room for a shortfall
	//seen on two steps running, a one-off step up is left to the recovery
	struct Lead
	{
		float predicted = 0;
		float drift = 0;
		bool valid = false;
	};
	//most closing a lead anticipates in one step, havok units
	constexpr float kMaxLead = 2.0f;

	//once per step before the solve, the closing speed to take off the stop's allowed approach
	inline float LeadSpeed(Lead& lead, float gap, float dt)
	{
		if (!lead.valid || !std::isfinite(gap) || !(dt > 0)) {
			lead.drift = 0;
			return 0;
		}
		float drift = lead.predicted - gap;
		if (!(drift > 0)) drift = 0;
		float steady = drift < lead.drift ? drift : lead.drift;
		lead.drift = drift;
		return (steady < kMaxLead ? steady : kMaxLead) / dt;
	}

	//after the solve, approach is the corner's closing speed the solve left
	inline void Remember(Lead& lead, float gap, float approach, float dt)
	{
		lead.valid = std::isfinite(gap) && std::isfinite(approach) && dt > 0;
		lead.predicted = lead.valid ? gap - approach * dt : 0;
	}

	//impulse change along the normal for one pass, accumulated is this step's impulse and never pulls
	inline float Step(float approach, float allowed, float inverseMass, float& accumulated)
	{
		if (!std::isfinite(approach) || !std::isfinite(allowed) || !std::isfinite(inverseMass)
			|| inverseMass <= 0) return 0;
		float next = accumulated + (approach - allowed) / inverseMass;
		if (next < 0) next = 0;
		float delta = next - accumulated;
		accumulated = next;
		return delta;
	}
}
