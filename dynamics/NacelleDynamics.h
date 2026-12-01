#pragma once

#include "RotorDynamics.h"

namespace NacelleDynamics
{
	//vanilla vertibirdencount01: left landed hold and cruise bind, in nif xyz radians
	constexpr float kParkedLeft = 0.4694328904f;
	constexpr float kParkedRight = -2.7003688812f;
	constexpr float kCruiseLeft = 1.3403650096f;
	constexpr float kCruiseRight = -1.7718497052f;
	constexpr float kHoverLeft = 0;
	constexpr float kHoverRight = -3.1415926536f;
	constexpr float kResponseSeconds = 0.65f;
	constexpr float kPoseTolerance = 0.0005f;
	constexpr float kHoverSpeed = 2.0f;
	constexpr float kCruiseSpeed = 10.0f;
	//the servo cue marks the start of a swing: the command has moved this far from the pose
	constexpr float kSwingCue = 0.12f;
	constexpr float kSwingSettled = 0.03f;

	enum Mode { kParked, kHover, kCruise };
	struct State
	{
		float left = kParkedLeft;
		float right = kParkedRight;
		Mode mode = kParked;
		bool swinging = false;
	};
	struct Input
	{
		bool flight = false;
		bool climb = false;
		float speed = 0;
	};

	inline State Target(const Input& in)
	{
		State out;
		if (!in.flight && !in.climb) return out;
		float blend = 0;
		if (std::isfinite(in.speed)) {
			//normal flight reaches 10-13 m/s; the profile top speed exceeds the planner's cap
			blend = RotorDynamics::Clamp((in.speed - kHoverSpeed) / (kCruiseSpeed - kHoverSpeed), 0, 1);
			blend = blend * blend * (3.0f - 2.0f * blend);
		}
		out.left = kHoverLeft + (kCruiseLeft - kHoverLeft) * blend;
		out.right = kHoverRight + (kCruiseRight - kHoverRight) * blend;
		out.mode = blend > 0 ? kCruise : kHover;
		return out;
	}

	inline bool Valid(float left, float right)
	{
		return std::isfinite(left) && std::isfinite(right)
			&& left >= kHoverLeft && left <= kCruiseLeft
			&& right >= kHoverRight && right <= kCruiseRight;
	}

	inline bool Update(State& st, const Input& in, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0 || dt > 0.5f) return false;
		State target = Target(in);
		float blend = 1.0f - std::exp(-dt / kResponseSeconds);
		st.left += (target.left - st.left) * blend;
		st.right += (target.right - st.right) * blend;
		if (std::fabs(target.left - st.left) < kPoseTolerance) st.left = target.left;
		if (std::fabs(target.right - st.right) < kPoseTolerance) st.right = target.right;
		//hysteresis keeps the mode steady when speed wavers at the transition
		Mode mode = target.mode;
		if (mode == kCruise && st.left < kCruiseLeft * (st.mode == kCruise ? 0.35f : 0.55f))
			mode = kHover;
		st.mode = mode;
		//the cue fires as a swing begins, when the command has pulled away from the pose,
		//and arms again once the pose has caught up
		float gap = std::fabs(target.left - st.left);
		bool begin = !st.swinging && gap > kSwingCue;
		if (begin) st.swinging = true;
		else if (st.swinging && gap < kSwingSettled) st.swinging = false;
		return begin;
	}

	inline bool Parked(const State& st)
	{
		return st.left == kParkedLeft && st.right == kParkedRight;
	}
}
