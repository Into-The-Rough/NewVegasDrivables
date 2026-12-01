#pragma once
#include "HavokBody.h"
#include "DynamicsCore.h"

namespace NativeTyreContact
{
	constexpr int kSamples = 7;
	constexpr float kShoulderBevel = 3.f;
	constexpr float kTreadInset = 6.f;
	constexpr float kLongitudinalFraction = .5f;
	constexpr float kFullContactGap = 1.f;
	constexpr float kReleaseGap = 3.f;

	inline HavokBody::WheelSupportOffset Offset(float axisX, float axisY, float axisZ,
		float radius, float halfWidth, float scale, int sample)
	{
		if (sample < 0 || sample >= kSamples) return {};
		float side = sample == 3 || sample == 5 ? -1.f : sample == 4 || sample == 6 ? 1.f : 0;
		float longitudinal = sample == 1 ? radius * kLongitudinalFraction
			: sample == 2 ? -radius * kLongitudinalFraction : 0;
		//the native tyre compound has a three-unit radial shoulder bevel
		float radial = sample == 3 || sample == 4 ? radius - kShoulderBevel
			: HavokBody::WheelCircleDepth(radius, longitudinal);
		if (sample >= 5) halfWidth = halfWidth > kTreadInset ? halfWidth - kTreadInset : 0;
		auto result = HavokBody::WheelCylinderSupportOffset(axisX, axisY, axisZ,
			radial, halfWidth, scale, side);
		float horizontal = std::sqrt(axisX * axisX + axisY * axisY);
		if (!result.valid || !std::isfinite(horizontal) || horizontal < .001f) return {};
		result.x += axisY / horizontal * longitudinal * scale;
		result.y -= axisX / horizontal * longitudinal * scale;
		return result;
	}

	inline float Support(float gap)
	{
		return std::isfinite(gap)
			? DrivingDynamics::ContactSupport(gap, kFullContactGap, kReleaseGap) : 0;
	}
}
