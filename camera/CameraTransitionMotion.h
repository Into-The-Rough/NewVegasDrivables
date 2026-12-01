#pragma once

#include <cmath>

namespace CameraTransitionMotion
{
	constexpr float kCorrectionResponse = 12.0f;
	constexpr float kCorrectionSpeed = 360.0f;

	inline float CollisionWeight(float progress, float releaseSpan = 0.30f)
	{
		float enter = (progress - 0.12f) / 0.20f;
		float leave = (1.0f - progress) / releaseSpan;
		float edge = enter < leave ? enter : leave;
		if (edge <= 0) return 0;
		if (edge >= 1) return 1;
		return edge * edge * (3.0f - 2.0f * edge);
	}

	//rotations are row-major and map local to parent, as NiMatrix33
	inline void SourceInTarget(const float* sourcePosition, const float* sourceRotation,
		const float* targetPosition, const float* targetRotation, float* position, float* rotation)
	{
		for (int i = 0; i < 3; i++) {
			position[i] = 0;
			for (int r = 0; r < 3; r++)
				position[i] += targetRotation[r * 3 + i] * (sourcePosition[r] - targetPosition[r]);
			for (int j = 0; j < 3; j++) {
				rotation[i * 3 + j] = 0;
				for (int r = 0; r < 3; r++)
					rotation[i * 3 + j] += targetRotation[r * 3 + i] * sourceRotation[r * 3 + j];
			}
		}
	}

	//the player's look as a frame on the pivot, columns right, forward, up, pitch positive looks down
	inline void LookFrame(float yaw, float pitch, const float* pivot, float* position, float* rotation)
	{
		float sy = std::sin(yaw), cy = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
		const float frame[9] = {cy, sy * cp, sy * sp, -sy, cy * cp, cy * sp, 0, -sp, cp};
		for (int i = 0; i < 3; i++) position[i] = pivot[i];
		for (int i = 0; i < 9; i++) rotation[i] = frame[i];
	}

	//the source pose moved and turned with the target since the pose was taken
	inline void CarriedSource(const float* position, const float* rotation,
		const float* targetPosition, const float* targetRotation, float* sourcePosition, float* sourceRotation)
	{
		for (int i = 0; i < 3; i++) {
			sourcePosition[i] = targetPosition[i];
			for (int c = 0; c < 3; c++)
				sourcePosition[i] += targetRotation[i * 3 + c] * position[c];
			for (int j = 0; j < 3; j++) {
				sourceRotation[i * 3 + j] = 0;
				for (int k = 0; k < 3; k++)
					sourceRotation[i * 3 + j] += targetRotation[i * 3 + k] * rotation[k * 3 + j];
			}
		}
	}

	template <class Vector>
	struct CollisionCorrection
	{
		//nivector3's default constructor does not initialize its coordinates
		Vector offset = { 0, 0, 0 };

		void Update(const Vector& requested, float dt)
		{
			if (!std::isfinite(dt) || dt <= 0 || dt > 0.2f
				|| !std::isfinite(requested.x) || !std::isfinite(requested.y)
				|| !std::isfinite(requested.z)) return;
			float dx = requested.x - offset.x;
			float dy = requested.y - offset.y;
			float dz = requested.z - offset.z;
			float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
			if (!std::isfinite(distance) || distance <= 0) return;
			float blend = 1.0f - std::exp(-kCorrectionResponse * dt);
			float limit = kCorrectionSpeed * dt / distance;
			if (blend > limit) blend = limit;
			offset.x += dx * blend;
			offset.y += dy * blend;
			offset.z += dz * blend;
		}
	};
}
