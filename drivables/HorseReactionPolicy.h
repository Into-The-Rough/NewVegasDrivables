#pragma once
#include <cmath>
namespace HorseReactionPolicy
{
	struct State { float arousal = 0, alarmCooldown = 0, calmCooldown = 0, breath = 0; bool recovery = false; };
	inline void Step(State& state, float dt, float nerve, float bond)
	{
		if (!std::isfinite(dt) || dt <= 0) return;
		float before = state.arousal;
		state.arousal = std::fmax(0.f, state.arousal - dt*(.028f+.006f*nerve+.025f*bond));
		state.alarmCooldown = std::fmax(0.f, state.alarmCooldown-dt);
		state.calmCooldown = std::fmax(0.f, state.calmCooldown-dt);
		state.breath = std::fmax(0.f, state.breath-dt);
		if (before >= .12f && state.arousal < .12f) state.recovery = true;
	}
	inline bool Stimulus(State& state, float strength, float nerve, float bond)
	{
		if (!std::isfinite(strength) || strength <= 0) return false;
		float amount = std::fmin(1.f, strength)*(.85f-.07f*nerve-.2f*bond);
		state.arousal = std::fmin(1.f, std::fmax(state.arousal, amount) + amount*.15f);
		state.recovery = false;
		if (state.alarmCooldown > 0 || amount < .025f) return false;
		state.alarmCooldown = 5;
		state.breath = 4;
		return true;
	}
	inline bool Calm(State& state)
	{
		if (state.calmCooldown > 0) return false;
		state.arousal *= .55f;
		state.calmCooldown = 8;
		state.breath = 4;
		return true;
	}
}
