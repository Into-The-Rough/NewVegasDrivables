#pragma once

#include "ParachutePolicy.h"
#include <algorithm>

namespace CompanionParachutePolicy
{
	constexpr unsigned kCapacity = 32;
	constexpr float kUnitsPerMetre = 70.0f;
	constexpr float kHavokPerMetre = 70.0f * 0.0699219f;
	constexpr float kCatchupSpeed = 16.0f;

	inline bool FlightAllowed(bool deployed, bool playerCanopyOpen, bool playerCutAway)
	{
		return playerCanopyOpen || (deployed && !playerCutAway);
	}

	struct Offset { float x, y; };

	inline Offset Formation(unsigned slot, float yaw)
	{
		float side = (slot % 2 ? -1.0f : 1.0f) * (4.0f + (slot / 2) * 3.0f);
		float back = -4.0f - (slot / 2) * 2.0f;
		return { (std::cos(yaw) * side + std::sin(yaw) * back) * kUnitsPerMetre,
			(-std::sin(yaw) * side + std::cos(yaw) * back) * kUnitsPerMetre };
	}

	inline ParachutePolicy::HorizontalVelocity Follow(
		ParachutePolicy::HorizontalVelocity velocity, float dx, float dy,
		float playerVX, float playerVY, float dt)
	{
		float targetX = playerVX + dx * 0.7f;
		float targetY = playerVY + dy * 0.7f;
		return ParachutePolicy::SteerHorizontal(velocity,
			targetX / kCatchupSpeed, targetY / kCatchupSpeed, kCatchupSpeed,
			ParachutePolicy::kOpenSteerResponse, ParachutePolicy::kOpenReleaseResponse, dt);
	}

	inline float Sink(float heightAbovePlayer, float playerSink)
	{
		float speed = playerSink + heightAbovePlayer * 0.35f;
		return (std::max)(ParachutePolicy::kOpenSinkSpeed,
			(std::min)(ParachutePolicy::kOpenFastSinkSpeed, speed));
	}
}
