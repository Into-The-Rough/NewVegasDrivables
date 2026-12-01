#pragma once
#include <cmath>

namespace Drivables::HordeElementPolicy
{
	enum Kind : unsigned { Cryo, Pyro };
	constexpr float kRadius=2200, kCryoSeconds=8, kSlow=0.2f;
	constexpr float kPyroSeconds=6, kBurnPerSecond=40, kImpostorHealth=100;
	struct State { float frost=0, fire=0, damage=0; };
	inline bool Near(float x, float y, float z)
	{
		return x*x+y*y+z*z<=kRadius*kRadius;
	}
	inline bool Active(const State& state) { return state.frost>0 || state.fire>0; }
	inline void Apply(State& state, Kind kind)
	{
		if (kind==Cryo) state.frost=kCryoSeconds;
		else state.fire=kPyroSeconds;
	}
	inline bool Step(State& state, float dt)
	{
		if (!std::isfinite(dt) || dt<=0) return false;
		float burn=state.fire<dt ? state.fire : dt;
		state.damage+=burn*kBurnPerSecond;
		state.fire-=burn;
		state.frost=state.frost>dt ? state.frost-dt : 0;
		return state.damage>=kImpostorHealth;
	}
}
