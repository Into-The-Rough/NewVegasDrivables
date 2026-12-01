#pragma once

#include <cmath>

namespace HorseGunPosePolicy
{
	constexpr float kPi = 3.14159265358979323846f;
	constexpr float kMountedPoseYawLimit = kPi * 75.0f / 180.0f;
	constexpr float kMountedFireYawLimit = kPi * 0.5f;
	//fastest the pose's yaw follows its aim in radians a second, an aim that flips across the back swings the arm through the front
	constexpr float kMountedPoseYawRate = kPi * 3.0f;
	constexpr unsigned kSectorCount = 5;
	constexpr float kSectorYaw[kSectorCount] = {
		-kPi, -kPi * 0.5f, 0, kPi * 0.5f, kPi
	};

	struct SectorBlend
	{
		unsigned lower;
		float amount;
	};

	struct Quaternion
	{
		float w, x, y, z;
	};

	inline float ClampMountedAimYaw(float yaw)
	{
		if (!std::isfinite(yaw)) return 0;
		if (yaw < -kMountedPoseYawLimit) return -kMountedPoseYawLimit;
		if (yaw > kMountedPoseYawLimit) return kMountedPoseYawLimit;
		return yaw;
	}

	inline float FollowMountedAimYaw(float current, float target, float dt)
	{
		if (!std::isfinite(target)) target = 0;
		if (!std::isfinite(current)) return target;
		if (!std::isfinite(dt) || dt <= 0) return current;
		float step = kMountedPoseYawRate * (dt < 0.1f ? dt : 0.1f);
		float gap = target - current;
		if (std::fabs(gap) <= step) return target;
		return current + (gap > 0 ? step : -step);
	}

	inline bool MountedAimWithinFireArc(float yaw)
	{
		return std::isfinite(yaw) && yaw >= -kMountedFireYawLimit
			&& yaw <= kMountedFireYawLimit;
	}

	inline SectorBlend SelectSector(float yaw)
	{
		if (!std::isfinite(yaw)) yaw = 0;
		if (yaw <= kSectorYaw[0]) return { 0, 0 };
		if (yaw >= kSectorYaw[kSectorCount - 1])
			return { kSectorCount - 2, 1 };
		for (unsigned i = 0; i + 1 < kSectorCount; ++i)
			if (yaw <= kSectorYaw[i + 1])
				return { i, (yaw - kSectorYaw[i])
					/ (kSectorYaw[i + 1] - kSectorYaw[i]) };
		return { kSectorCount - 2, 1 };
	}

	inline bool Normalize(const Quaternion& input, Quaternion& output)
	{
		float lengthSq = input.w * input.w + input.x * input.x
			+ input.y * input.y + input.z * input.z;
		if (!std::isfinite(lengthSq) || lengthSq < 0.000001f) return false;
		float inverse = 1.0f / std::sqrt(lengthSq);
		output = { input.w * inverse, input.x * inverse,
			input.y * inverse, input.z * inverse };
		return true;
	}

	inline bool BlendQuaternion(const Quaternion& first, const Quaternion& second,
		float amount, Quaternion& output)
	{
		Quaternion a, b;
		if (!Normalize(first, a) || !Normalize(second, b)) return false;
		if (amount <= 0) { output = a; return true; }
		if (amount >= 1) { output = b; return true; }
		float dot = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
		if (dot < 0) {
			dot = -dot;
			b = { -b.w, -b.x, -b.y, -b.z };
		}
		if (dot > 1.0f) dot = 1.0f;
		Quaternion blended;
		//xnvse's slerp body is not linked here and its boundary path leaves xmm0 undefined
		if (dot > 0.9995f) {
			blended = { a.w + (b.w - a.w) * amount,
				a.x + (b.x - a.x) * amount,
				a.y + (b.y - a.y) * amount,
				a.z + (b.z - a.z) * amount };
		}
		else {
			float angle = std::acos(dot);
			float sine = std::sin(angle);
			if (!std::isfinite(sine) || std::fabs(sine) < 0.000001f) return false;
			float firstWeight = std::sin((1.0f - amount) * angle) / sine;
			float secondWeight = std::sin(amount * angle) / sine;
			blended = { a.w * firstWeight + b.w * secondWeight,
				a.x * firstWeight + b.x * secondWeight,
				a.y * firstWeight + b.y * secondWeight,
				a.z * firstWeight + b.z * secondWeight };
		}
		return Normalize(blended, output);
	}
}
