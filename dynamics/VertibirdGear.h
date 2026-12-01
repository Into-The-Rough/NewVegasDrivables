#pragma once

#include <cmath>

namespace VertibirdGear
{
	constexpr float kTravelSeconds = 3.0f;
	constexpr float kRestGap = 32.0f;
	//the folding path reaches 109 units below the hull origin at scale one
	constexpr float kTravelGap = 135.0f;
	constexpr float kApproachSpeed = 14.0f;

	enum Request { kHold, kDeploy, kRetract };
	enum Mode { kAuto, kDown, kUp };
	struct Input
	{
		bool support = false;
		bool powered = false;
		float gap = 0;
		float speed = 0;
		float verticalSpeed = 0;
		float verticalCommand = 0;
		float scale = 1;
	};
	struct State
	{
		bool down = false;
		Mode mode = kAuto;
		Request pending = kHold;
		float dwell = 0;
	};

	inline bool Valid(const Input& in)
	{
		return in.support && std::isfinite(in.gap) && in.gap >= -10.0f
			&& std::isfinite(in.speed) && in.speed >= 0
			&& std::isfinite(in.verticalSpeed) && std::isfinite(in.verticalCommand)
			&& std::isfinite(in.scale) && in.scale > 0;
	}

	inline bool InitialDown(const Input& in)
	{
		return Valid(in) && in.gap <= 300.0f * in.scale
			&& in.speed <= kApproachSpeed && in.verticalSpeed < 0.5f;
	}

	inline Request Update(State& st, const Input& in, float dt)
	{
		Request want = kHold;
		bool timeValid = std::isfinite(dt) && dt > 0 && dt <= 0.5f;
		if (st.mode != kAuto && in.powered && timeValid
			&& std::isfinite(in.scale) && in.scale > 0) {
			bool down = st.mode == kDown;
			//the folding path passes below the deployed wheels; lift clear before retracting
			bool clearance = Valid(in) && in.gap > (kTravelGap + 20.0f) * in.scale;
			if (down != st.down && (down || clearance)) want = down ? kDeploy : kRetract;
		}
		else if (st.mode == kAuto && Valid(in) && in.powered && timeValid) {
			float gap = in.gap / in.scale;
			float sink = -in.verticalSpeed * 70.0f / in.scale;
			if (sink < 0) sink = 0;
			float approach = kTravelGap + sink * (kTravelSeconds + 1.25f);
			if (approach < 650.0f) approach = 650.0f;
			if (approach > 2800.0f) approach = 2800.0f;
			bool descend = in.verticalSpeed < -0.5f || in.verticalCommand < -0.5f;
			bool climb = in.verticalSpeed > 0.5f || in.verticalCommand > 0.5f;
			if (!st.down && !climb && in.speed <= kApproachSpeed
				&& ((descend && gap < approach) || (gap < 300.0f && in.speed < 4.0f)))
				want = kDeploy;
			else if (st.down && gap > 450.0f && !descend
				&& (climb || in.speed > kApproachSpeed || gap > 900.0f))
				want = kRetract;
		}
		if (want == kHold || want != st.pending) st.dwell = 0;
		st.pending = want;
		if (want == kHold) return kHold;
		st.dwell += dt;
		return st.mode != kAuto || st.dwell >= (want == kDeploy ? 0.5f : 0.75f) ? want : kHold;
	}

	inline Mode Cycle(State& st)
	{
		st.mode = st.mode == kAuto ? kDown : st.mode == kDown ? kUp : kAuto;
		st.pending = kHold;
		st.dwell = 0;
		return st.mode;
	}

	inline void Adopt(State& st, bool down)
	{
		st.down = down;
		st.pending = kHold;
		st.dwell = 0;
	}

	inline float MinimumGap(bool available, bool down, bool moving, float scale)
	{
		return available && std::isfinite(scale) && scale > 0
			? (moving ? kTravelGap : down ? kRestGap : 0) * scale : 0;
	}
}
