#pragma once

#include <cmath>

namespace MissileSteering
{
	struct Vector { float x, y, z; };
	inline bool Normalize(Vector& v)
	{
		float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
		if (!std::isfinite(length) || length < 0.0001f) return false;
		v.x /= length;
		v.y /= length;
		v.z /= length;
		return true;
	}

	inline Vector Direction(float pitch, float yaw)
	{
		float horizontal = std::cos(pitch);
		return { std::sin(yaw) * horizontal, std::cos(yaw) * horizontal, -std::sin(pitch) };
	}

	inline bool Turn(Vector current, Vector target, float radians, Vector& result)
	{
		if (!Normalize(current) || !Normalize(target) || !std::isfinite(radians) || radians < 0)
			return false;
		float dot = current.x * target.x + current.y * target.y + current.z * target.z;
		dot = dot < -1.0f ? -1.0f : dot > 1.0f ? 1.0f : dot;
		float angle = std::acos(dot);
		if (angle <= radians || angle < 0.0001f) {
			result = target;
			return true;
		}
		Vector tangent = { target.x - current.x * dot, target.y - current.y * dot,
			target.z - current.z * dot };
		if (!Normalize(tangent)) {
			//opposite directions need a deterministic turn plane
			tangent = std::fabs(current.z) < 0.9f
				? Vector{ -current.y, current.x, 0 } : Vector{ 0, -current.z, current.y };
			if (!Normalize(tangent)) return false;
		}
		float c = std::cos(radians), s = std::sin(radians);
		result = { current.x * c + tangent.x * s, current.y * c + tangent.y * s,
			current.z * c + tangent.z * s };
		return Normalize(result);
	}
}
