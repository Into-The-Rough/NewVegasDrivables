#pragma once

#include "MissileSteering.h"
#include <algorithm>

namespace MissilePrediction
{
	using MissileSteering::Vector;
	constexpr float kTurnRate = 1.5707963f;
	constexpr float kMaxLeadSeconds = 4.0f;
	constexpr float kMaxTargetSpeed = 6000.0f;
	constexpr float kMaxStep = 0.2f;
	enum class Phase { Direct, Loft, Terminal };
	struct State
	{
		Vector launch{}, previousTarget{}, velocity{};
		float loftHeight = 0, progress = 0;
		bool sampledVelocity = false;
		Phase phase = Phase::Direct;
	};
	struct Solution
	{
		Vector aim{}, intercept{};
		float seconds = 0, leadSeconds = 0;
		bool estimateValid = false;
	};
	inline bool Finite(Vector v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}
	inline Vector Sub(Vector a, Vector b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	inline float Dot(Vector a, Vector b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	inline float Length(Vector v) { return std::sqrt(Dot(v, v)); }
	inline bool Intercept(Vector offset, Vector velocity, float speed, float& seconds)
	{
		seconds = 0;
		if (!Finite(offset) || !Finite(velocity) || !std::isfinite(speed) || speed <= 1) return false;
		double a = double(velocity.x) * velocity.x + double(velocity.y) * velocity.y
			+ double(velocity.z) * velocity.z - double(speed) * speed;
		double b = 2.0 * (double(offset.x) * velocity.x + double(offset.y) * velocity.y
			+ double(offset.z) * velocity.z);
		double c = double(offset.x) * offset.x + double(offset.y) * offset.y + double(offset.z) * offset.z;
		if (c < 1) return true;
		double t = -1;
		if (std::fabs(a) <= double(speed) * speed * 0.000001) {
			if (b < -0.0001) t = -c / b;
		}
		else {
			double discriminant = b * b - 4.0 * a * c;
			if (discriminant < 0) return false;
			//q avoids cancellation when the approaching target is nearly as fast as the missile
			double q = -0.5 * (b + std::copysign(std::sqrt(discriminant), b));
			double first = q / a, second = std::fabs(q) > 0.000001 ? c / q : -1;
			if (first >= 0) t = first;
			if (second >= 0 && (t < 0 || second < t)) t = second;
		}
		if (!std::isfinite(t) || t < 0 || t > kMaxLeadSeconds) return false;
		seconds = float(t);
		return true;
	}
	inline void Begin(State& state, Vector launch, Vector target, float speed)
	{
		state = State{};
		state.launch = launch;
		state.previousTarget = target;
		if (!Finite(launch) || !Finite(target) || !std::isfinite(speed) || speed <= 1) return;
		Vector delta = Sub(target, launch);
		float horizontal = std::hypot(delta.x, delta.y);
		if (horizontal < (std::max)(5000.0f, speed * 0.20f) || std::fabs(delta.z) > horizontal) return;
		//the parabola's curvature stays below half the available turn rate at native speed
		state.loftHeight = (std::min)({ 1800.0f, horizontal * 0.10f,
			kTurnRate * horizontal * horizontal * 0.045f / speed });
		if (state.loftHeight >= 60) state.phase = Phase::Loft;
	}
	inline bool Sample(State& state, Vector target, float dt)
	{
		if (!Finite(target) || !std::isfinite(dt) || dt <= 0) return false;
		Vector delta = Sub(target, state.previousTarget);
		float travel = Length(delta);
		if (!std::isfinite(travel) || travel > (std::max)(2000.0f, kMaxTargetSpeed * dt * 2)) return false;
		state.previousTarget = target;
		if (dt > kMaxStep) {
			state.velocity = {};
			state.sampledVelocity = false;
			state.phase = Phase::Terminal;
			return true;
		}
		Vector measured{ delta.x / dt, delta.y / dt, delta.z / dt };
		float speed = Length(measured);
		if (speed > kMaxTargetSpeed) {
			float scale = kMaxTargetSpeed / speed;
			measured = { measured.x * scale, measured.y * scale, measured.z * scale };
		}
		float blend = state.sampledVelocity ? 1.0f - std::exp(-dt / 0.10f) : 1.0f;
		state.velocity.x += (measured.x - state.velocity.x) * blend;
		state.velocity.y += (measured.y - state.velocity.y) * blend;
		state.velocity.z += (measured.z - state.velocity.z) * blend;
		state.sampledVelocity = true;
		return Finite(state.velocity);
	}
	inline Vector Curve(Vector start, Vector end, float height, float u)
	{
		return { start.x + (end.x - start.x) * u, start.y + (end.y - start.y) * u,
			start.z + (end.z - start.z) * u + 4.0f * height * u * (1.0f - u) };
	}
	inline bool Solve(State& state, Vector position, Vector target, float speed, Solution& result)
	{
		result = Solution{};
		if (!Finite(position) || !Finite(target) || !Finite(state.velocity)
			|| !std::isfinite(speed) || speed <= 1) return false;
		result.intercept = target;
		result.estimateValid = Intercept(Sub(target, position), state.velocity, speed, result.leadSeconds);
		if (result.estimateValid) {
			result.intercept.x += state.velocity.x * result.leadSeconds;
			result.intercept.y += state.velocity.y * result.leadSeconds;
			result.intercept.z += state.velocity.z * result.leadSeconds;
			result.seconds = result.leadSeconds;
		}
		result.aim = result.intercept;
		if (state.phase == Phase::Loft) {
			Vector chord = Sub(result.intercept, state.launch), travelled = Sub(position, state.launch);
			float horizontal = std::hypot(chord.x, chord.y);
			float progress = horizontal > 1 ? (travelled.x * chord.x + travelled.y * chord.y)
				/ (horizontal * horizontal) : 1;
			state.progress = std::clamp((std::max)(state.progress, progress), 0.0f, 1.0f);
			float lookAhead = horizontal > 1 ? (std::max)(speed * 0.09f, horizontal * 0.10f) / horizontal : 1;
			float aimProgress = (std::min)(1.0f, state.progress + lookAhead);
			if (aimProgress >= 1 || !result.estimateValid) state.phase = Phase::Terminal;
			else {
				result.aim = Curve(state.launch, result.intercept, state.loftHeight, aimProgress);
				float path = 0;
				Vector previous = position;
				for (int i = 1; i <= 4; ++i) {
					float u = state.progress + (1.0f - state.progress) * (float(i) / 4.0f);
					Vector next = Curve(state.launch, result.intercept, state.loftHeight, u);
					path += Length(Sub(next, previous));
					previous = next;
				}
				result.seconds = (std::max)(result.seconds, path / speed);
			}
		}
		if (!std::isfinite(result.seconds) || result.seconds > kMaxLeadSeconds) result.estimateValid = false;
		return Finite(result.aim) && Finite(result.intercept);
	}
}
