#pragma once

#include <cmath>

namespace Drivables::TankFlamerPolicy
{
	constexpr float kPulseInterval = 0.125f;
	constexpr float kFuelPerPulse = 0.25f;
	constexpr float kHeatPerPulse = 0.03125f;
	constexpr float kCoolingPerSecond = 0.125f;
	constexpr float kRestartHeat = 0.25f;

	enum class Status { Idle, Blocked, Release, Cooling, Empty, Waiting, Ready };

	struct State
	{
		float heat = 0;
		float cooldown = 0;
		bool overheated = false;
		bool releaseRequired = false;
	};

	inline bool HasFuel(float fuel)
	{
		return std::isfinite(fuel) && fuel >= kFuelPerPulse;
	}

	inline Status Advance(State& state, float dt, bool held, bool allowed, float fuel)
	{
		if (!held) state.releaseRequired = false;
		if (!allowed && held) state.releaseRequired = true;
		if (!std::isfinite(dt) || dt <= 0) return Status::Blocked;
		//a stalled frame must not book a long cooling interval or a catch-up burst
		bool stalled = dt > 0.25f;
		if (stalled) dt = 0.25f;
		bool firing = allowed && held && !state.releaseRequired
			&& !state.overheated && HasFuel(fuel);
		state.cooldown -= dt;
		float earliest = firing && !stalled ? -kPulseInterval * 0.5f : 0;
		if (state.cooldown < earliest) state.cooldown = earliest;
		if (!firing) {
			float cooling = kCoolingPerSecond * dt;
			state.heat = state.heat > cooling ? state.heat - cooling : 0;
		}
		if (state.overheated && state.heat <= kRestartHeat && !held)
			state.overheated = false;
		if (!allowed) return Status::Blocked;
		if (!held) return Status::Idle;
		if (state.releaseRequired) return Status::Release;
		if (state.overheated) return Status::Cooling;
		if (!HasFuel(fuel)) return Status::Empty;
		return state.cooldown > 0 ? Status::Waiting : Status::Ready;
	}

	//reserve before native dispatch so a callback save cannot capture a free shot
	inline bool Reserve(State& state, float& fuel)
	{
		if (state.overheated || state.releaseRequired || state.cooldown > 0
			|| !HasFuel(fuel)) return false;
		fuel -= kFuelPerPulse;
		state.heat += kHeatPerPulse;
		if (state.heat >= 1) {
			state.heat = 1;
			state.overheated = true;
		}
		state.cooldown += kPulseInterval;
		return true;
	}
}
