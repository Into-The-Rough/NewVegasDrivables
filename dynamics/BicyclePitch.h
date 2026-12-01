#pragma once

#include <cmath>

namespace BicyclePitch
{
	inline bool Damp(const float* rotation, const float* angular, const float* groundUp,
		float support, float dt, float* result)
	{
		for (int i = 0; i < 9; ++i)
			if (!std::isfinite(rotation[i])) return false;
		for (int i = 0; i < 3; ++i)
			if (!std::isfinite(angular[i]) || !std::isfinite(groundUp[i])) return false;
		if (!std::isfinite(support) || support <= 0.1f || !std::isfinite(dt) || dt <= 0)
			return false;
		float normalLength = 0, up = 0, leftUp = 0;
		for (int i = 0; i < 3; ++i) {
			normalLength += groundUp[i] * groundUp[i];
			up += rotation[i * 3 + 2] * groundUp[i];
			leftUp += rotation[i * 3 + 1] * groundUp[i];
		}
		if (std::fabs(normalLength - 1.0f) > 0.01f || up < 0.6f) return false;
		float axis[3], length = 0;
		for (int i = 0; i < 3; ++i) {
			axis[i] = rotation[i * 3 + 1] - groundUp[i] * leftUp;
			length += axis[i] * axis[i];
		}
		if (!std::isfinite(length) || length < 0.25f || length > 2.25f) return false;
		length = std::sqrt(length);
		float rate = 0;
		for (int i = 0; i < 3; ++i) {
			axis[i] /= length;
			rate += angular[i] * axis[i];
		}
		if (!std::isfinite(rate) || std::fabs(rate) > 4.0f) return false;
		if (dt > 0.05f) dt = 0.05f;
		if (support > 1) support = 1;
		float delta = rate * (std::exp(-8.0f * support * dt) - 1.0f);
		float limit = 12.0f * support * dt;
		if (delta > limit) delta = limit;
		else if (delta < -limit) delta = -limit;
		//remove pitch energy without pulling the frame towards a target pose
		for (int i = 0; i < 3; ++i) result[i] = angular[i] + axis[i] * delta;
		return std::fabs(delta) > 0.000001f;
	}
}
