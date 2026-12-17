#pragma once
#include <cmath>

//a mount that rams throws part of its weight into what it sprints at
namespace Drivables::MountChargePolicy {
	constexpr float kUnitsPerMetre = 70.0f;
	//a rider in the open comes off when the ride under them is knocked this many m/s
	constexpr float kUnseatSpeedChange = 1.5f;
	//seconds before the same hull takes another charge
	constexpr float kHullCooldown = 1.0f;
	//how far off the travel line a body met at the mount's flank is thrown, and the least any body is
	constexpr float kAside = 1.0f;
	constexpr float kAsideLeast = 0.35f;

	inline bool Charging(float speed, float sprintThreshold, float ramMass)
	{
		return ramMass > 0 && sprintThreshold > 0 && std::isfinite(speed) && speed >= sprintThreshold;
	}

	//m/s a hull gains when the mount's ram weight and the hull go on together
	inline float HullSpeedChange(float speed, float ramMass, float hullMass)
	{
		if (!std::isfinite(speed) || !(speed > 0) || !(ramMass > 0) || !(hullMass > 0)) return 0;
		return speed / kUnitsPerMetre * ramMass / (ramMass + hullMass);
	}

	inline bool Unseats(float speedChange)
	{
		return speedChange >= kUnseatSpeedChange;
	}

	//a body is thrown along the mount's travel and out to the side it stands on, never straight down the path
	inline void ThrowDirection(float forwardX, float forwardY, float toX, float toY, float halfWidth, float& outX, float& outY)
	{
		float rightX = forwardY, rightY = -forwardX;
		float side = toX * rightX + toY * rightY;
		float share = halfWidth > 0 && std::isfinite(side) ? side / halfWidth : 0;
		if (share > 1.0f) share = 1.0f;
		if (share < -1.0f) share = -1.0f;
		if (std::fabs(share) < kAsideLeast) share = side < 0 ? -kAsideLeast : kAsideLeast;
		float x = forwardX + rightX * share * kAside, y = forwardY + rightY * share * kAside;
		float length = std::sqrt(x * x + y * y);
		if (!(length > 1e-4f)) {
			outX = forwardX;
			outY = forwardY;
			return;
		}
		outX = x / length;
		outY = y / length;
	}
}
