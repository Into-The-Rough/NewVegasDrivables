#pragma once
#include <cmath>

namespace Drivables::DrivingCameraHandoffPolicy {
	constexpr float kDuration = 0.6f;
	constexpr float kConverge = 0.25f;
	//steepest entry slope that keeps the converge ease monotonic
	constexpr float kMaximumSlope = 3.0f;

	struct Point {
		float x = 0, y = 0, z = 0;
	};

	inline Point operator+(Point a, Point b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

	inline Point operator-(Point a, Point b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

	inline Point operator*(Point a, float s) { return {a.x * s, a.y * s, a.z * s}; }

	struct State {
		float elapsed = 0, converge = 0, slope = 0;
		bool started = false, refused = false;
		Point offset;
	};

	inline float Ease(float t)
	{
		t = std::fmin(1.0f, std::fmax(0.0f, t));
		return t * t * (3 - 2 * t);
	}

	inline float Converge(float u, float slope)
	{
		u = std::fmin(1.0f, std::fmax(0.0f, u));
		return slope * u + (3 - 2 * slope) * u * u + (slope - 2) * u * u * u;
	}

	inline float ClosingSlope(float elapsed)
	{
		float t = std::fmin(1.0f, std::fmax(0.0f, elapsed / kDuration));
		float remaining = (1 - t) * (1 - t) * (1 + 2 * t);
		float rate = 6 * t * (1 - t) / kDuration;
		if (rate * kConverge >= kMaximumSlope * remaining) return kMaximumSlope;
		return rate * kConverge / remaining;
	}

	inline float Rotation(const State& state) { return Ease(state.elapsed / kDuration); }

	inline bool Done(const State& state)
	{
		return state.elapsed >= kDuration && (!state.refused || state.converge >= kConverge);
	}

	//last is the previous output, carried is that output moved with the rider since
	template<class Clear>
	Point Advance(State& state, float dt, Point source, Point last, Point carried, Point target, Clear&& clear)
	{
		bool first = !state.started;
		float before = state.elapsed;
		state.started = true;
		state.elapsed = std::fmin(kDuration, state.elapsed + dt);
		if (!state.refused) {
			Point next = source + (target - source) * Rotation(state);
			//the step taken this frame, then the rest of the way to the chase placement
			if (clear(last, next) && clear(next, target)) return next;
			state.refused = true;
			state.offset = carried - target;
			state.slope = ClosingSlope(before);
			//no blended frame is on screen yet, so a refused route takes the chase placement at once
			state.converge = first ? kConverge : 0;
		}
		state.converge = std::fmin(kConverge, state.converge + dt);
		return target + state.offset * (1 - Converge(state.converge / kConverge, state.slope));
	}
}
