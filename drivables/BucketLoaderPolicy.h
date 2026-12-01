#pragma once
#include <cmath>

namespace Drivables::BucketLoader
{
	struct Pose { float yaw = 0, lift = 0, dump = 0; };
	struct Input { float yaw = 0, lift = 0, dump = 0; };
	constexpr float kYawLimit = 1.570796327f;
	constexpr float kLiftMin = -.01f, kLiftMax = .32f, kDumpMax = .95f;
	constexpr float kDumpLift = .20f;
	constexpr float kYawRate = .06f, kLiftRate = .06f, kDumpRate = .20f;

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : value > high ? high : value;
	}

	inline bool Valid(const Pose& pose)
	{
		return std::isfinite(pose.yaw) && std::isfinite(pose.lift) && std::isfinite(pose.dump)
			&& std::fabs(pose.yaw) <= kYawLimit && pose.lift >= kLiftMin
			&& pose.lift <= kLiftMax && pose.dump >= 0 && pose.dump <= kDumpMax
			&& (pose.dump == 0 || pose.lift >= kDumpLift);
	}

	inline bool Stowed(const Pose& pose)
	{
		return pose.yaw == 0 && pose.lift == 0 && pose.dump == 0;
	}

	inline float Axis(float value)
	{
		return std::isfinite(value) ? Clamp(value, -1, 1) : 0;
	}

	inline float Approach(float value, float step)
	{
		return value > step ? value - step : value < -step ? value + step : 0;
	}

	inline Pose Advance(const Pose& pose, Input input, float simulationStep, bool stowing)
	{
		if (!Valid(pose) || !std::isfinite(simulationStep) || simulationStep <= 0 || simulationStep > .1f)
			return pose;
		Pose next = pose;
		if (stowing) {
			//fold the bucket and raise a lowered boom before swinging the cabin home
			next.dump = Approach(pose.dump, kDumpRate * simulationStep);
			if (pose.lift < 0) next.lift = Approach(pose.lift, kLiftRate * simulationStep);
			else if (next.dump == 0) next.yaw = Approach(pose.yaw, kYawRate * simulationStep);
			if (next.yaw == 0 && next.dump == 0) next.lift = Approach(pose.lift, kLiftRate * simulationStep);
		} else {
			next.yaw = Clamp(pose.yaw + Axis(input.yaw) * kYawRate * simulationStep, -kYawLimit, kYawLimit);
			next.lift = Clamp(pose.lift + Axis(input.lift) * kLiftRate * simulationStep, kLiftMin, kLiftMax);
			next.dump = Clamp(pose.dump + Axis(input.dump) * kDumpRate * simulationStep, 0, kDumpMax);
			if (next.dump > pose.dump && next.lift < kDumpLift) next.dump = pose.dump;
			if (next.dump > 0 && next.lift < kDumpLift) next.lift = kDumpLift;
		}
		return next;
	}
}
