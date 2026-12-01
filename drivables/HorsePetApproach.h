#pragma once
#include <cmath>
#include <cstdint>

namespace HorsePetApproach
{
	constexpr float kFeetSide = 42.5f;
	constexpr float kNeckForward = 59.0f;
	constexpr float kClearSide = 90.0f;
	constexpr float kArrive = 4.0f;
	constexpr float kContactArrive = .5f;
	constexpr float kContactYaw = .0001f;
	constexpr float kMaximumDistance = 320.0f;
	constexpr float kTurnRate = 3.0f;
	struct Point { float side = 0, forward = 0; };
	struct Progress
	{
		float best = -1, stalled = 0;
		bool moving = false;
		bool Blocked(float distance, float dt, bool walking)
		{
			moving |= walking;
			if (best < 0 || distance < best - .25f) { best = distance; stalled = 0; }
			else if (moving) stalled += dt;
			return stalled > 1.5f;
		}
	};

	inline float StepBudget(float distance)
	{
		return std::isfinite(distance) && distance > kContactArrive ? distance - kContactArrive * .5f : 0;
	}

	inline float TurnStep(float delta, float dt)
	{
		float remaining = std::fabs(delta);
		float rate = remaining * 10.0f;
		if (rate > kTurnRate) rate = kTurnRate;
		float step = rate * dt;
		if (step > remaining || (remaining < .005f && remaining <= kTurnRate * dt)) step = remaining;
		return std::copysign(step, delta);
	}

	inline float StepScale(float length, float budget)
	{
		if (!std::isfinite(length) || length <= 0) return 1;
		if (!std::isfinite(budget) || budget <= 0) return 0;
		return length > budget ? budget / length : 1;
	}

	struct Route
	{
		Point points[3];
		unsigned count = 0;
		float sign = 1;
	};

	inline Route Plan(float side, float forward)
	{
		Route route;
		route.sign = side < 0 ? -1.0f : 1.0f;
		//keep the walk beside the body and head before turning inward to the neck.
		if (forward < 28 || forward > 88) {
			if (std::fabs(side) < kClearSide)
				route.points[route.count++] = { route.sign * kClearSide, forward };
			route.points[route.count++] = { route.sign * kClearSide, kNeckForward };
		}
		route.points[route.count++] = { route.sign * kFeetSide, kNeckForward };
		return route;
	}

	struct ReleaseGate
	{
		std::uint32_t held = 0;
		bool sampled = false;
		std::uint32_t Update(std::uint32_t down)
		{
			if (!sampled) { sampled = true; held = down; return 0; }
			held &= down;
			return down & ~held;
		}
	};
}
