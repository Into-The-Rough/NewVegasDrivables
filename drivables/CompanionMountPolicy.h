#pragma once

#include <cmath>

namespace CompanionMountPolicy
{
	enum CatchupReason { kNoCatchup, kSceneUnavailable, kFellBehind, kStalled };

	//teammates crossing a gate on their own follow ai arrive after the player
	constexpr float kTravelGatherSeconds = 12.0f;

	struct CatchupState
	{
		float unavailable = 0;
		float distant = 0;
		float stalled = 0;
		float retry = 0;
	};

	inline CatchupReason StepCatchup(CatchupState& state, bool following,
		bool ready, bool held, float gap, float speedMS, unsigned recoveries, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0 || dt > 0.2f) return kNoCatchup;
		if (state.retry > 0) state.retry -= dt;
		if (!following || held || !std::isfinite(gap) || !std::isfinite(speedMS)) {
			state.unavailable = state.distant = state.stalled = 0;
			return kNoCatchup;
		}
		state.unavailable = ready ? 0 : state.unavailable + dt;
		state.distant = gap > 2000.0f ? state.distant + dt : 0;
		state.stalled = ready && gap > 300.0f && speedMS < 1.0f
			? state.stalled + dt : 0;
		if (state.retry > 0) return kNoCatchup;
		CatchupReason reason = state.unavailable >= 1.0f ? kSceneUnavailable
			: state.distant >= 3.0f ? kFellBehind
			: ready && gap > 300.0f && (state.stalled >= 12.0f || recoveries >= 3)
				? kStalled : kNoCatchup;
		if (reason != kNoCatchup) {
			state.unavailable = state.distant = state.stalled = 0;
			state.retry = 5.0f;
		}
		return reason;
	}

	struct Point
	{
		float x = 0;
		float y = 0;
	};

	constexpr unsigned kTrailCapacity = 64;
	constexpr float kTrailSpacing = 100.0f;
	constexpr float kTrailResetDistance = 1400.0f;

	struct Trail
	{
		Point points[kTrailCapacity];
		unsigned count = 0;
	};

	inline void ResetTrail(Trail& trail)
	{
		trail.count = 0;
	}

	inline bool RecordTrail(Trail& trail, float x, float y)
	{
		if (!std::isfinite(x) || !std::isfinite(y)) {
			ResetTrail(trail);
			return false;
		}
		if (trail.count) {
			float dx = x - trail.points[0].x;
			float dy = y - trail.points[0].y;
			float distanceSq = dx * dx + dy * dy;
			if (distanceSq < kTrailSpacing * kTrailSpacing) return false;
			if (distanceSq > kTrailResetDistance * kTrailResetDistance)
				ResetTrail(trail);
		}
		unsigned last = trail.count < kTrailCapacity
			? trail.count : kTrailCapacity - 1;
		for (unsigned i = last; i > 0; i--)
			trail.points[i] = trail.points[i - 1];
		trail.points[0] = { x, y };
		if (trail.count < kTrailCapacity) trail.count++;
		return true;
	}

	inline Point TrailFormation(const Trail& trail, float leaderX, float leaderY,
		float leaderHeading, float side, float back, bool& usedTrail)
	{
		usedTrail = false;
		float heading = leaderHeading;
		Point point = {
			leaderX - std::sin(heading) * back,
			leaderY - std::cos(heading) * back
		};
		float remaining = back > 0 ? back : 0;
		float newerX = leaderX, newerY = leaderY;
		bool found = remaining <= 0;
		for (unsigned i = 0; i < trail.count && !found; i++) {
			float dx = newerX - trail.points[i].x;
			float dy = newerY - trail.points[i].y;
			float length = std::sqrt(dx * dx + dy * dy);
			if (length < 1.0f) continue;
			heading = std::atan2(dx, dy);
			if (remaining <= length) {
				float fraction = remaining / length;
				point.x = newerX + (trail.points[i].x - newerX) * fraction;
				point.y = newerY + (trail.points[i].y - newerY) * fraction;
				found = true;
				usedTrail = true;
			}
			else {
				remaining -= length;
				newerX = trail.points[i].x;
				newerY = trail.points[i].y;
			}
		}
		if (!found) heading = leaderHeading;
		point.x += std::cos(heading) * side;
		point.y -= std::sin(heading) * side;
		return point;
	}

	inline char FoldPathChar(char c)
	{
		if (c == '/') return '\\';
		return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
	}

	inline bool PathEquals(const char* left, const char* right)
	{
		if (!left || !right) return false;
		while (*left && *right) {
			if (FoldPathChar(*left++) != FoldPathChar(*right++)) return false;
		}
		return !*left && !*right;
	}

	inline bool HumanSkeleton(const char* path)
	{
		if (!path || !*path) return false;
		const char* withMeshes = "meshes\\characters\\_male\\skeleton.nif";
		const char* relative = "characters\\_male\\skeleton.nif";
		return PathEquals(path, relative) || PathEquals(path, withMeshes);
	}

	inline Point Formation(float x, float y, float heading, unsigned slot)
	{
		float side = 280.0f + (slot / 2) * 70.0f;
		if (!(slot & 1)) side = -side;
		float back = 140.0f + (slot / 2) * 260.0f;
		Point out;
		out.x = x - std::sin(heading) * back + std::cos(heading) * side;
		out.y = y - std::cos(heading) * back - std::sin(heading) * side;
		return out;
	}

	inline float CruiseMS(float playerSpeedGU, float gapGU, float topSpeedGU)
	{
		float player = std::fabs(playerSpeedGU) / 70.0f;
		float catchup = (gapGU - 220.0f) / 350.0f;
		if (catchup < 0) catchup = 0;
		else if (catchup > 1) catchup = 1;
		float target = player + catchup * 4.0f;
		if (player > 0.5f && target < 3.0f) target = 3.0f;
		float top = topSpeedGU / 70.0f;
		if (top > 0.5f && target > top) target = top;
		return target > 0.55f ? target : 0.55f;
	}

	inline float CatchupTopGU(float playerSpeedGU, float configuredTopGU)
	{
		float needed = std::fabs(playerSpeedGU) + 280.0f;
		return configuredTopGU > needed ? configuredTopGU : needed;
	}
}
