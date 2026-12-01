#pragma once

#include <cmath>
#include <cstdint>

namespace RotorcraftDamage
{
	constexpr float kContactSeconds = 0.06f;
	constexpr float kAirborneSeconds = 0.15f;
	constexpr float kGearSafeSpeed = 3.0f;
	constexpr float kBellySafeSpeed = 0.75f;
	constexpr float kReferenceCrashMultiplier = 0.02f;

	inline float Clamp(float x, float lo, float hi)
	{
		return x < lo ? lo : x > hi ? hi : x;
	}

	struct Performance
	{
		float lift = 1;
		float yaw = 0;
		float vibration = 0;
		float rattle = 0;
		unsigned stage = 0;
	};

	inline Performance Evaluate(float health, float time, float rotor, bool airborne,
		std::uint32_t hullID)
	{
		Performance out;
		if (!std::isfinite(health) || !std::isfinite(time) || !std::isfinite(rotor)) return out;
		health = Clamp(health, 0, 1);
		float wear = Clamp((0.70f - health) / 0.70f, 0, 1);
		out.stage = health < 0.20f ? 3 : health < 0.40f ? 2 : health < 0.70f ? 1 : 0;
		float wave = 0.5f + 0.5f * std::sin(time * 2.1f);
		out.lift = Clamp(1.0f - wear * 0.72f - wear * wear * wave * 0.12f, 0.18f, 1);
		float activity = Clamp(rotor, 0, 1);
		activity *= activity;
		out.rattle = wear * activity;
		out.vibration = 0.004f * wear * activity;
		if (airborne)
			out.yaw = (hullID & 1 ? -1.0f : 1.0f) * 0.10f * wear * wear
				* (0.8f + 0.2f * wave) * activity;
		return out;
	}

	struct Input
	{
		std::uint32_t hull = 0, generation = 0, world = 0;
		float x = 0, y = 0, z = 0;
		float gap = 0, restGap = 0, scale = 1;
		float inwardSpeed = 0, planarSpeed = 0;
		float verticalSpeed = 0;
		bool valid = false, support = false, gearDown = false;
	};

	struct State
	{
		Input previous;
		float airTime = 0, contactTime = 0, impactSpeed = 0;
		bool initialized = false, armed = false, candidate = false, belly = false;
	};

	struct Contact
	{
		float speed = 0, damageFraction = 0, scrape = 0, shake = 0;
		bool touchdown = false, belly = false;
	};

	inline Contact Update(State& state, const Input& in, float dt)
	{
		Contact out;
		if (!in.valid || !std::isfinite(dt) || dt <= 0 || dt > 0.2f
			|| !std::isfinite(in.x) || !std::isfinite(in.y) || !std::isfinite(in.z)
			|| !std::isfinite(in.gap) || !std::isfinite(in.restGap)
			|| !std::isfinite(in.scale) || in.scale <= 0
			|| !std::isfinite(in.inwardSpeed) || in.inwardSpeed < 0
			|| !std::isfinite(in.planarSpeed) || in.planarSpeed < 0
			|| !std::isfinite(in.verticalSpeed)) {
			state = State();
			return out;
		}
		const Input& prev = state.previous;
		float dx = in.x - prev.x, dy = in.y - prev.y, dz = in.z - prev.z;
		float allowance = 100.0f + (prev.planarSpeed + std::fabs(prev.verticalSpeed)) * dt * 140.0f;
		if (!state.initialized || prev.hull != in.hull || prev.world != in.world
			|| prev.generation != in.generation || dx * dx + dy * dy + dz * dz > allowance * allowance) {
			state = State();
			state.initialized = true;
			state.previous = in;
			return out;
		}
		float clearance = in.gap - (in.gearDown ? in.restGap : 0);
		float safe = in.gearDown ? kGearSafeSpeed : kBellySafeSpeed;
		bool stoppedHard = prev.inwardSpeed > safe
			&& prev.inwardSpeed - in.inwardSpeed > (prev.inwardSpeed * 0.5f > 1.5f
				? prev.inwardSpeed * 0.5f : 1.5f);
		bool touching = in.support && clearance <= 3.0f * in.scale
			&& in.gap >= -12.0f * in.scale && (in.verticalSpeed < 0.75f || stoppedHard);
		if (!in.support || clearance > 14.0f * in.scale) {
			state.airTime += dt;
			if (state.airTime >= kAirborneSeconds) state.armed = true;
		}
		else state.airTime = 0;
		if (!touching) {
			state.contactTime = 0;
			state.candidate = false;
		}
		else if (state.armed) {
			if (!state.candidate) {
				state.candidate = true;
				state.belly = !in.gearDown;
				state.impactSpeed = prev.inwardSpeed > in.inwardSpeed
					? prev.inwardSpeed : in.inwardSpeed;
			}
			state.contactTime += dt;
			//a real collision can bounce before the gentle-contact dwell completes
			if (state.contactTime >= kContactSeconds || stoppedHard) {
				out.touchdown = true;
				out.belly = state.belly;
				out.speed = state.impactSpeed;
				safe = out.belly ? kBellySafeSpeed : kGearSafeSpeed;
				out.damageFraction = Clamp((out.speed * out.speed - safe * safe)
					/ (out.belly ? 100.0f : 180.0f), 0, 1.1f);
				out.shake = Clamp(out.speed / 9.0f + (out.belly ? 0.15f : 0), 0.08f, 1);
				state.armed = state.candidate = false;
				state.contactTime = 0;
			}
		}
		if (touching && !in.gearDown && in.planarSpeed > 0.75f) {
			out.scrape = Clamp(in.planarSpeed / 15.0f, 0, 1);
			out.damageFraction += (0.008f + 0.025f * out.scrape) * dt;
		}
		state.previous = in;
		return out;
	}
}
