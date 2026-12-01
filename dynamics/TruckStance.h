#pragma once
#include <cmath>

namespace TruckStance
{
	constexpr float kMaxDrop = 12, kMaxLift = 45, kMaxTravel = 60;
	constexpr float kMinAxisZ = 0.9f, kMaxAxisZ = 1.1f;
	struct Wheel
	{
		float clearance = 0, travel = 0, axisZ = 1, up = 0, down = 0;
	};
	struct Pose
	{
		float rootDelta = 0, travel[6] = {};
	};

	inline bool Solve(const Wheel (&wheels)[6], Pose& out)
	{
		float lower = -kMaxDrop, upper = kMaxLift, mean = 0;
		float required[6];
		for (int i = 0; i < 6; i++) {
			const Wheel& w = wheels[i];
			if (!std::isfinite(w.clearance) || !std::isfinite(w.travel)
				|| !std::isfinite(w.axisZ) || w.axisZ < kMinAxisZ || w.axisZ > kMaxAxisZ
				|| !std::isfinite(w.up) || !std::isfinite(w.down)
				|| w.up < 0 || w.down < 0 || w.up > kMaxTravel || w.down > kMaxTravel) return false;
			required[i] = w.travel * w.axisZ - w.clearance;
			float lo = required[i] - w.up * w.axisZ;
			float hi = required[i] + w.down * w.axisZ;
			if (lo > lower) lower = lo;
			if (hi < upper) upper = hi;
			mean += required[i] / 6;
		}
		if (lower > upper) return false;
		Pose next;
		next.rootDelta = mean < lower ? lower : mean > upper ? upper : mean;
		for (int i = 0; i < 6; i++)
			next.travel[i] = (required[i] - next.rootDelta) / wheels[i].axisZ;
		out = next;
		return true;
	}
}
