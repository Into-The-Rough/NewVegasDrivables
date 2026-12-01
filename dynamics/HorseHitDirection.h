#pragma once

#include <cmath>

namespace HorseHitDirection
{
	enum Direction : unsigned
	{
		kFrontLeft,
		kFrontRight,
		kLeft,
		kRight,
		kBackLeft,
		kBackRight,
		kDirectionCount
	};

	inline Direction Select(float horseYaw, float sourceDeltaX,
		float sourceDeltaY, bool fallbackRight)
	{
		if (!std::isfinite(horseYaw) || !std::isfinite(sourceDeltaX)
			|| !std::isfinite(sourceDeltaY))
			return fallbackRight ? kFrontRight : kFrontLeft;
		float distance = std::sqrt(sourceDeltaX * sourceDeltaX
			+ sourceDeltaY * sourceDeltaY);
		if (!(distance > 0.001f))
			return fallbackRight ? kFrontRight : kFrontLeft;
		float sine = std::sin(horseYaw), cosine = std::cos(horseYaw);
		float forward = sourceDeltaX * sine + sourceDeltaY * cosine;
		float side = sourceDeltaX * cosine - sourceDeltaY * sine;
		bool right = std::fabs(side) > 0.001f ? side > 0 : fallbackRight;
		if (forward > distance * 0.5f)
			return right ? kFrontRight : kFrontLeft;
		if (forward < distance * -0.5f)
			return right ? kBackRight : kBackLeft;
		return right ? kRight : kLeft;
	}
}
