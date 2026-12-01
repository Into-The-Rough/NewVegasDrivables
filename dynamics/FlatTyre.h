#pragma once

#include <cmath>
#include <cstdint>

namespace FlatTyre {
	constexpr float kPoppedGrip = 0.55f;
	constexpr float kMinimumSteeringG = 0.05f;

	inline float PatchGrip(std::uint32_t popped, int patch, bool tandemRear, float grip = kPoppedGrip)
	{
		if (tandemRear && patch >= 2) {
			float tandem = std::sqrt(grip), result = 1;
			if (popped & (1u << patch)) result *= tandem;
			if (popped & (1u << (patch + 2))) result *= tandem;
			return result;
		}
		return popped & (1u << patch) ? grip : 1.0f;
	}

	inline float StanceLimit(float share, float hullClearance)
	{
		return std::isfinite(share) && share > 0 && std::isfinite(hullClearance) && hullClearance > 0
			? share * hullClearance
			: 0;
	}

	//the lowest mean surface grip of an axle carrying a flat, 0 when no axle is flat
	inline float FlatAxleGrip(const float (&friction)[4], std::uint32_t popped,
		bool tandemRear, bool singleTrack, float grip = kPoppedGrip)
	{
		float lowest = 0;
		for (int axle = 0; axle < 2; axle++) {
			int first = axle * 2, last = singleTrack ? first : first + 1;
			bool flat = false;
			for (int patch = first; patch <= last; patch++)
				flat |= PatchGrip(popped, patch, tandemRear, grip) < 1;
			if (!flat) continue;
			float total = 0;
			int count = 0;
			for (int patch = first; patch <= last; patch++) {
				if (!std::isfinite(friction[patch]) || friction[patch] <= 0) continue;
				total += friction[patch] * PatchGrip(popped, patch, tandemRear, grip);
				count++;
			}
			if (!count) continue;
			float mean = total / count;
			if (lowest == 0 || mean < lowest) lowest = mean;
		}
		return lowest;
	}

	inline float SteeringLimit(float limitG, float flatAxleGrip)
	{
		if (!std::isfinite(flatAxleGrip) || flatAxleGrip <= 0 || !(flatAxleGrip < limitG)) return limitG;
		return flatAxleGrip > kMinimumSteeringG ? flatAxleGrip : kMinimumSteeringG;
	}

	//metres per second where the pull and the flap loop reach full strength
	constexpr float kPullFullSpeed = 12.0f;
	constexpr float kRearPullShare = 0.5f;

	//steer share that turns the car at pullG against its own steering limit
	inline float PullShare(float pullG, float limitG)
	{
		if (!std::isfinite(pullG) || pullG <= 0 || !std::isfinite(limitG) || limitG <= 0) return 0;
		float share = pullG / limitG;
		return share > 1 ? 1 : share;
	}

	//steer command offset toward the flats, six wheels, right wheels odd and right steer positive
	inline float PullSteer(const float* deflate, float speed, float pullG, float limitG)
	{
		float share = PullShare(pullG, limitG);
		if (share <= 0 || !deflate || !std::isfinite(speed)) return 0;
		float pace = std::fabs(speed) / kPullFullSpeed;
		if (pace > 1) pace = 1;
		float bias = 0;
		for (int w = 0; w < 6; w++) {
			float flat = deflate[w];
			flat = !std::isfinite(flat) || flat <= 0 ? 0 : flat >= 1 ? 1 : flat;
			if (flat > 0) bias += ((w & 1) ? 1.0f : -1.0f) * flat * (w < 2 ? 1.0f : kRearPullShare);
		}
		return bias * share * pace * (speed >= 0 ? 1.0f : -1.0f);
	}
}
