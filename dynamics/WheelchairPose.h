#pragma once

#include "RiderIK.h"

namespace WheelchairPose {
	constexpr RiderIK::Vec3 kSeat = {-10.0f, 0, 14.0f};
	constexpr float kCycle = 2.4f;
	constexpr float kPush = 1.3f;
	constexpr float kHandPitch = 0.976f;
	constexpr float kPlateRise = 0.4971f, kPlateRun = 0.8677f;

	inline void Advance(float& phase, float speed, float dt)
	{
		if (!std::isfinite(speed) || !std::isfinite(dt) || dt <= 0 || dt >= 0.1f) return;
		if (std::fabs(speed) > 0.4f) phase += speed * dt * 0.008f;
		else phase -= phase * 4.0f * dt;
		phase = std::fmod(phase, kCycle);
		if (phase < 0) phase += kCycle;
	}

	struct HandTarget {
		RiderIK::Vec3 wrist;
		float rotation[9];
	};

	inline HandTarget Hand(float phase, bool left)
	{
		float stroke = phase / kPush, lift = 0;
		if (phase > kPush) {
			float recovery = (phase - kPush) / (kCycle - kPush);
			stroke = 1.0f - recovery;
			lift = std::sin(recovery * 3.14159265f) * 3.0f;
		}
		float angle = 0.22f + stroke * 0.35f;
		float side = left ? 1.0f : -1.0f;
		RiderIK::Vec3 radial = {std::sin(angle), 0, std::cos(angle)};
		float sine = std::sin(kHandPitch), cosine = std::cos(kHandPitch);
		RiderIK::Vec3 x = {-radial.x * cosine, side * sine, -radial.z * cosine};
		RiderIK::Vec3 y = {-radial.x * sine, -side * cosine, -radial.z * sine};
		RiderIK::Vec3 z = {x.y * y.z - x.z * y.y, x.z * y.x - x.x * y.z, x.x * y.y - x.y * y.x};
		//palm vertex 135 in the vanilla hand mesh, mirrored across its local z axis
		RiderIK::Vec3 palm = {6.77f, 1.32f, -side * 0.4f};
		RiderIK::Vec3 wrist = {-23.901f + radial.x * 24.0f, side * 32.3f, 28.117f + radial.z * 24.0f + lift};
		wrist = RiderIK::AddScaled(wrist, x, -palm.x);
		wrist = RiderIK::AddScaled(wrist, y, -palm.y);
		wrist = RiderIK::AddScaled(wrist, z, -palm.z);
		return {wrist, {x.x, y.x, z.x, x.y, y.y, z.y, x.z, y.z, z.z}};
	}

	inline RiderIK::Vec3 Ankle(bool left)
	{
		return {38.0f, left ? 18.5f : -18.5f, 23.5f};
	}
}
