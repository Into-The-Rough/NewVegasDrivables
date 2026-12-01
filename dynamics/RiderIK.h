#pragma once

#include <cmath>

//bicycle rider limb maths shared by RiderAnim.cpp and its harness, no engine
//types. vectors are plain world triples, the caller aims the bones
namespace RiderIK
{
	struct Vec3 { float x = 0, y = 0, z = 0; };

	inline Vec3 Sub(const Vec3& a, const Vec3& b)
	{
		return { a.x - b.x, a.y - b.y, a.z - b.z };
	}
	inline Vec3 AddScaled(const Vec3& a, const Vec3& b, float scale)
	{
		return { a.x + b.x * scale, a.y + b.y * scale, a.z + b.z * scale };
	}
	inline float Dot(const Vec3& a, const Vec3& b)
	{
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}
	inline float Length(const Vec3& v)
	{
		return std::sqrt(Dot(v, v));
	}
	inline bool Normalize(Vec3& v)
	{
		float length = Length(v);
		if (length < 0.0001f) return false;
		float inverse = 1.0f / length;
		v.x *= inverse;
		v.y *= inverse;
		v.z *= inverse;
		return true;
	}
	inline bool Finite(const Vec3& v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	constexpr float kMinBoneLength = 0.1f;
	constexpr float kReachPad = 0.05f;
	//elbows sit back, out and down from the shoulder
	inline Vec3 ArmPole(const Vec3& shoulder, const Vec3& forward,
		const Vec3& up, const Vec3& outward)
	{
		Vec3 pole = AddScaled(shoulder, forward, -8.0f);
		pole = AddScaled(pole, outward, 26.0f);
		return AddScaled(pole, up, -8.0f);
	}
	//knees bend forward and a touch outward on a bicycle
	inline Vec3 LegPole(const Vec3& hip, const Vec3& forward,
		const Vec3& up, const Vec3& outward)
	{
		Vec3 pole = AddScaled(hip, forward, 26.0f);
		pole = AddScaled(pole, outward, 5.0f);
		return AddScaled(pole, up, -4.0f);
	}

	struct TwoBone
	{
		Vec3 joint;
		float solveDistance = 0;
	};
	inline bool SameBend(const Vec3& root, const Vec3& joint, const Vec3& end,
		const Vec3& nextRoot, const Vec3& nextJoint, const Vec3& nextEnd)
	{
		auto normal = [](const Vec3& a, const Vec3& b, const Vec3& c) {
			Vec3 u = Sub(c, a), v = Sub(b, a);
			return Vec3{ u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x };
		};
		Vec3 before = normal(root, joint, end);
		return Dot(before, before) < 1 || Dot(before, normal(nextRoot, nextJoint, nextEnd)) > 0;
	}

	//joint position for a two-bone chain reaching for target, the reach clamped
	//just inside fully straight and fully folded, the joint pushed to the pole
	//side of the root-target line, poleFallback when the pole lies on that line
	inline bool SolveTwoBone(const Vec3& root, const Vec3& joint, const Vec3& end,
		const Vec3& target, const Vec3& pole, const Vec3& poleFallback, TwoBone& out)
	{
		if (!Finite(root) || !Finite(joint) || !Finite(end) || !Finite(target)
			|| !Finite(pole) || !Finite(poleFallback))
			return false;
		float upperLength = Length(Sub(joint, root));
		float lowerLength = Length(Sub(end, joint));
		Vec3 direction = Sub(target, root);
		float targetDistance = Length(direction);
		if (!Normalize(direction) || upperLength < kMinBoneLength
			|| lowerLength < kMinBoneLength)
			return false;
		float solveDistance = targetDistance;
		float maximum = upperLength + lowerLength - kReachPad;
		float minimum = std::fabs(upperLength - lowerLength) + kReachPad;
		if (solveDistance > maximum) solveDistance = maximum;
		else if (solveDistance < minimum) solveDistance = minimum;
		float along = (upperLength * upperLength - lowerLength * lowerLength
			+ solveDistance * solveDistance) / (2.0f * solveDistance);
		float heightSq = upperLength * upperLength - along * along;
		float height = std::sqrt(heightSq > 0 ? heightSq : 0);
		Vec3 poleDirection = Sub(pole, root);
		poleDirection = AddScaled(poleDirection, direction, -Dot(poleDirection, direction));
		if (!Normalize(poleDirection)) poleDirection = poleFallback;
		out.joint = AddScaled(root, direction, along);
		out.joint = AddScaled(out.joint, poleDirection, height);
		out.solveDistance = solveDistance;
		return true;
	}

	//ankle rides above and behind the spindle so the ball of the foot takes the platform
	constexpr float kPedalAnkleUp = 3.5f;
	constexpr float kPedalAnkleForward = -4.5f;

	struct KickOffsets
	{
		float up = 0;
		float forward = 0;
		float side = 0;
	};

	//rear foot steps off, sweeps the ground, returns to the deck, offsets from
	//the socket along the rider's up, forward and side axes for phase 0..1
	inline bool KickFootOffsets(float phase, bool rearIsR, KickOffsets& out)
	{
		if (!std::isfinite(phase) || phase < 0 || phase > 1.0f) return false;
		float down, fore, ground;
		if (phase < 0.22f) {
			float t = phase / 0.22f;
			down = t * 8.2f; fore = t * 9.0f; ground = 0;
		}
		else if (phase < 0.62f) {
			float t = (phase - 0.22f) / 0.40f;
			down = 8.2f; fore = 9.0f - t * 26.0f; ground = 0;
		}
		else {
			float t = (phase - 0.62f) / 0.38f;
			down = (1.0f - t) * 8.2f; fore = (t - 1.0f) * 17.0f;
			ground = std::sin(t * 3.14159f) * 3.0f;
		}
		out.up = kPedalAnkleUp - down + ground;
		out.forward = fore + kPedalAnkleForward;
		out.side = rearIsR ? -6.0f : 6.0f;
		return true;
	}

	//ankles never solve below the probed ground, a buried or nosed deck reads
	//as bent knees instead of feet through the road
	inline bool AnkleFloor(float groundZ, float& floor)
	{
		floor = groundZ + 8.0f;
		return std::isfinite(floor) && floor > -90000.0f && floor < 90000.0f;
	}
	inline float ClampAnkleZ(float z, float floor)
	{
		return z < floor ? floor : z;
	}

	//feet turn across the board with the stance, the rear more than the front
	inline void StanceFootYaw(bool rearIsR, float weight, float& yawL, float& yawR)
	{
		float sign = rearIsR ? -1.0f : 1.0f;
		yawL = sign * (rearIsR ? 0.35f : 0.65f) * weight;
		yawR = sign * (rearIsR ? 0.65f : 0.35f) * weight;
	}
}
