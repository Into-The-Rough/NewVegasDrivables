#pragma once
#include "DrivingCameraClearancePolicy.h"
#include <cstdint>

namespace Drivables::CameraObstructionPolicy {
	constexpr float kAnchorResetDistance = 1000;
	constexpr float kFallbackStepMin = 24;
	constexpr float kFallbackRadiusScale = 4;
	constexpr float kAimCorrectionRate = 1.570796327f;
	constexpr float kFullTurn = 6.283185307f;
	constexpr float kPitchLimit = 1.483529864f;

	struct Point {
		float x = 0, y = 0, z = 0;

		Point operator+(const Point& b) const { return {x + b.x, y + b.y, z + b.z}; }

		Point operator-(const Point& b) const { return {x - b.x, y - b.y, z - b.z}; }

		Point operator*(float s) const { return {x * s, y * s, z * s}; }
	};

	inline float Length(Point p) { return std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z); }

	struct State {
		Point position, anchor;
		uint32_t owner = 0, frame = 0;
		float clearTime = 0;
		bool valid = false, displaced = false;
	};

	inline bool Current(const State& state, uint32_t owner, Point anchor)
	{
		return state.valid && state.owner == owner && Length(anchor - state.anchor) < kAnchorResetDistance;
	}

	//each candidate and its path are checked in the current world, including an unchanged previous view
	template<class Query>
	bool Fallback(const State& state, uint32_t owner, Point anchor, Point requested, float radius, Query& query, Point& result)
	{
		bool previous = Current(state, owner, anchor);
		Point carried = previous ? state.position + anchor - state.anchor : requested;
		float step = std::fmax(kFallbackStepMin, radius * kFallbackRadiusScale);
		Point side = {requested.y - anchor.y, anchor.x - requested.x, 0};
		float sideLength = Length(side);
		side = sideLength > 0.01f ? side * (step / sideLength) : Point{step, 0, 0};
		Point candidates[] = {carried, previous ? state.position : requested, requested,
			carried + Point{0, 0, -step}, carried + Point{0, 0, step}, carried + side, carried - side};
		for (Point candidate : candidates) {
			if (Length(candidate - anchor) > Length(requested - anchor) + step * 2) continue;
			if (!query.ClearPoint(candidate)) continue;
			if (previous && !query.ClearPath(state.position, candidate)) continue;
			result = candidate;
			return true;
		}
		return false;
	}

	inline float Elapsed(const State& state, uint32_t frame, float dt)
	{
		return state.frame != frame && std::isfinite(dt) && dt > 0 && dt <= 0.2f ? dt : 0;
	}

	template<class Query>
	Point Recover(State& state, uint32_t owner, uint32_t frame, float dt, Point anchor, Point target, Query& query)
	{
		if (!Current(state, owner, anchor) || !state.displaced) return target;
		float elapsed = Elapsed(state, frame, dt);
		state.clearTime = std::fmin(DrivingCameraClearancePolicy::kClearDwell, state.clearTime + elapsed);
		Point carried = state.position + anchor - state.anchor;
		Point delta = target - carried;
		float distance = Length(delta);
		float step = state.clearTime >= DrivingCameraClearancePolicy::kClearDwell
			? DrivingCameraClearancePolicy::kRecoverySpeed * elapsed
			: 0;
		Point next = distance > step && distance > 0 ? carried + delta * (step / distance) : target;
		if (query.ClearPoint(next) && query.ClearPath(state.position, next)) {
			if (distance <= step) state.displaced = false;
			return next;
		}
		//the old view has become unsafe, the caller's newly checked normal position wins
		state.displaced = false;
		return target;
	}

	inline void Remember(State& state, uint32_t owner, uint32_t frame, Point anchor, Point position, bool blocked)
	{
		if (state.owner != owner) state = {};
		state.owner = owner;
		state.frame = frame;
		state.anchor = anchor;
		state.position = position;
		state.valid = true;
		if (blocked) {
			state.displaced = true;
			state.clearTime = 0;
		}
	}

	inline float Wrap(float angle) { return std::remainder(angle, kFullTurn); }

	struct AimState {
		uint32_t owner = 0, frame = 0;
		float yaw = 0, pitch = 0;
		bool valid = false;
	};

	inline Point Aim(AimState& state, uint32_t owner, uint32_t frame, float dt, Point mouse, Point target)
	{
		if (Length(target) < 0.001f) target = mouse;
		float mouseYaw = std::atan2(mouse.x, mouse.y), mousePitch = std::atan2(mouse.z, std::hypot(mouse.x, mouse.y));
		float yaw = Wrap(std::atan2(target.x, target.y) - mouseYaw);
		float pitch = std::atan2(target.z, std::hypot(target.x, target.y)) - mousePitch;
		if (!state.valid || state.owner != owner) {
			state = {owner, frame, yaw, pitch, true};
		} else {
			float step = frame != state.frame && std::isfinite(dt) && dt > 0 && dt <= 0.2f ? kAimCorrectionRate * dt : 0;
			state.yaw = Wrap(state.yaw + std::fmax(-step, std::fmin(step, Wrap(yaw - state.yaw))));
			state.pitch += std::fmax(-step, std::fmin(step, pitch - state.pitch));
			state.frame = frame;
		}
		float finalPitch = mousePitch + state.pitch, finalYaw = mouseYaw + state.yaw;
		finalPitch = std::fmax(-kPitchLimit, std::fmin(kPitchLimit, finalPitch));
		state.pitch = finalPitch - mousePitch;
		return {std::sin(finalYaw) * std::cos(finalPitch), std::cos(finalYaw) * std::cos(finalPitch), std::sin(finalPitch)};
	}
}
