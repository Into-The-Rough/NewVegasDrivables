#pragma once

#include <cmath>
#include <cstdint>

namespace HorseExperiencePolicy
{
	constexpr std::uint32_t kMaximumBond = 10000;
	constexpr std::uint32_t kCareCooldownMS = 300000;

	struct State
	{
		std::uint8_t speed = 0;
		std::uint8_t endurance = 0;
		std::uint8_t nerve = 0;
		std::uint32_t bond = 0;
		std::uint32_t careCooldownMS = 0;
		std::uint32_t rideMS = 0;
	};

	inline State Generate(std::uint32_t refID)
	{
		//the load-order byte must not determine a horse's traits
		std::uint32_t seed = refID & 0x00FFFFFF;
		seed ^= seed >> 16;
		seed *= 0x7FEB352D;
		seed ^= seed >> 15;
		seed *= 0x846CA68B;
		seed ^= seed >> 16;
		State result;
		result.speed = result.endurance = result.nerve = 3;
		switch (seed % 4) {
		case 0: result.speed = 5; result.endurance = 2; result.nerve = 2; break;
		case 1: result.speed = 2; result.endurance = 5; result.nerve = 2; break;
		case 2: result.speed = 2; result.endurance = 2; result.nerve = 5; break;
		}
		return result;
	}

	inline bool Valid(const State& state)
	{
		return state.speed >= 1 && state.speed <= 5
			&& state.endurance >= 1 && state.endurance <= 5
			&& state.nerve >= 1 && state.nerve <= 5
			&& state.bond <= kMaximumBond
			&& state.careCooldownMS <= kCareCooldownMS && state.rideMS < 1000;
	}

	inline float Bond(const State& state)
	{
		return static_cast<float>(state.bond) / kMaximumBond;
	}

	inline float Speed(const State& state) { return 0.85f + 0.05f * state.speed; }
	inline int FriendlyHitAllowance(const State& state, bool combat)
	{
		if (state.bond >= 7500) return combat ? 8 : 4;
		if (state.bond >= 5000) return combat ? 6 : 3;
		if (state.bond >= 2500) return combat ? 4 : 3;
		return combat ? 3 : 2;
	}

	inline float Drain(const State& state) { return 1.45f - 0.15f * state.endurance; }
	inline float Recovery(const State& state)
	{
		return (0.70f + 0.10f * state.endurance) * (1.0f + 0.15f * Bond(state));
	}

	inline void Tick(State& state, std::uint32_t elapsedMS, bool riding)
	{
		state.careCooldownMS = state.careCooldownMS > elapsedMS
			? state.careCooldownMS - elapsedMS : 0;
		if (!riding || state.bond >= kMaximumBond) return;
		state.rideMS += elapsedMS;
		state.bond += state.rideMS / 1000;
		state.rideMS %= 1000;
		if (state.bond > kMaximumBond) state.bond = kMaximumBond;
	}

	inline bool Care(State& state, bool feeding)
	{
		if (state.careCooldownMS || state.bond >= kMaximumBond) return false;
		state.bond += feeding ? 150 : 100;
		if (state.bond > kMaximumBond) state.bond = kMaximumBond;
		state.careCooldownMS = kCareCooldownMS;
		return true;
	}

	struct Fright
	{
		float seconds = 0;
		float riderControl = 1;
		bool rear = false;
	};

	inline Fright Panic(const State& state, float strength)
	{
		Fright result;
		if (!std::isfinite(strength) || strength <= 0) return result;
		if (strength > 1) strength = 1;
		float trust = Bond(state);
		float resistance = 0.08f + 0.07f * state.nerve + 0.25f * trust;
		if (strength <= resistance) return result;
		float severity = (strength - resistance) / (1.0f - resistance);
		result.seconds = (0.75f + 2.5f * severity) * (1.0f - 0.35f * trust);
		result.riderControl = 0.30f + 0.05f * state.nerve + 0.25f * trust;
		result.rear = severity >= 0.55f;
		return result;
	}
}
