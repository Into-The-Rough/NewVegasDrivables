#pragma once

#include <cmath>

namespace RiderAlignment
{
	inline float PelvisGroundLift(float pelvisZ, float groundZ, float up)
	{
		if (!std::isfinite(pelvisZ) || !std::isfinite(up)
			|| !std::isfinite(groundZ) || groundZ <= -90000 || groundZ >= 90000) return 0;
		constexpr float kPelvisClearance = 12;
		constexpr float kInvertedBodyClearance = 45;
		up = std::fmax(0.0f, std::fmin(1.0f, up));
		return std::fmax(0.0f, groundZ + kPelvisClearance
			+ (1 - up) * kInvertedBodyClearance - pelvisZ);
	}

	template <class Vector>
	float PoseWeight(const Vector& pose, const Vector& rest, const Vector& full,
		float previous)
	{
		const Vector axis = { full.x - rest.x, full.y - rest.y, full.z - rest.z };
		float lengthSq = axis.x * axis.x + axis.y * axis.y + axis.z * axis.z;
		float projection = (pose.x - rest.x) * axis.x + (pose.y - rest.y) * axis.y
			+ (pose.z - rest.z) * axis.z;
		if (!std::isfinite(lengthSq) || !std::isfinite(projection)) return previous;
		constexpr float kMinPoseDisplacementSq = 0.0001f;
		if (lengthSq <= kMinPoseDisplacementSq) return 0;
		float weight = projection / lengthSq;
		return weight > 0 ? (weight < 1 ? weight : 1) : 0;
	}

	template <class Block>
	float Contribution(const Block& block)
	{
		auto* blend = block.blendInterpolator;
		if (!blend || !blend->interpArray || block.blendIdx >= blend->arraySize) return 0;
		const auto& item = blend->interpArray[block.blendIdx];
		if (!block.interpolator || item.interpolator != block.interpolator) return 0;
		//the engine's single-item path does not read the normalized weight
		if (blend->interpCount == 1 && blend->singleInterp == block.interpolator) return 1;
		float weight = item.normalizedWeight;
		return weight > 0 ? (weight < 1 ? weight : 1) : 0;
	}

	template <class Vector>
	Vector WeightedDelta(const Vector& anchor, const Vector& parent, float weight)
	{
		return { (anchor.x - parent.x) * weight,
			(anchor.y - parent.y) * weight, (anchor.z - parent.z) * weight };
	}
}
