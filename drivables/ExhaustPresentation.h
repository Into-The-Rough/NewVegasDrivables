#pragma once

#include <cmath>

namespace Drivables::ExhaustPresentation
{
	struct State
	{
		float engineAge = 0;
		float startPulse = 0;
		float loadTransient = 0;
		float loadHold = 0;
		float limiterPuff = 0;
		float limiterTimer = 0;
		float previousLoad = 0;
		float pulsePhase = 0;
		bool wasOn = false;
		bool wasRedlining = false;
	};

	struct Input
	{
		float dt = 0;
		float rpm = 0;
		float idleRPM = 800;
		float redlineRPM = 6300;
		float throttle = 0;
		float reverse = 0;
		float speed = 0;
		float topSpeed = 1;
		float healthFraction = 1;
		bool engineOn = false;
		bool sooty = false;
	};

	struct Output
	{
		float smokeScale = 0;
		float heatScale = 0.001f;
	};

	inline float Clamp(float value, float minimum, float maximum)
	{
		return value < minimum ? minimum : value > maximum ? maximum : value;
	}

	inline void Reset(State& state)
	{
		state = State();
	}

	inline Output Update(State& state, const Input& input)
	{
		Output output;
		float dt = Clamp(input.dt, 0.0f, 0.1f);
		if (!input.engineOn) {
			state.wasOn = false;
			state.engineAge = 0;
			state.startPulse = 0;
			state.loadTransient = 0;
			state.loadHold = 0;
			state.limiterPuff = 0;
			state.limiterTimer = 0;
			state.previousLoad = 0;
			state.wasRedlining = false;
			return output;
		}

		if (!state.wasOn) {
			state.wasOn = true;
			state.engineAge = 0;
			state.startPulse = 1;
			state.loadTransient = 0;
			state.loadHold = 0;
			state.limiterPuff = 0;
			state.limiterTimer = 0;
			state.previousLoad = 0;
			state.wasRedlining = false;
		}

		float load = Clamp(input.throttle > input.reverse
			? input.throttle : input.reverse, 0.0f, 1.0f);
		float loadRise = load - state.previousLoad;
		if (loadRise >= 0.35f) {
			state.loadTransient = 1.0f;
			state.loadHold = 0.3f;
		}
		state.previousLoad = load;
		if (state.loadHold > 0)
			state.loadHold = Clamp(state.loadHold - dt, 0.0f, 0.3f);
		else
			state.loadTransient = Clamp(state.loadTransient - dt * 1.35f, 0.0f, 1.0f);
		state.startPulse = Clamp(state.startPulse - dt * 1.35f, 0.0f, 1.0f);
		state.limiterPuff = Clamp(state.limiterPuff - dt * 2.8f, 0.0f, 1.0f);
		state.engineAge += dt;

		float rpmRange = input.redlineRPM - input.idleRPM;
		float rpm = rpmRange > 1 ? (input.rpm - input.idleRPM) / rpmRange : 0;
		rpm = Clamp(rpm, 0.0f, 1.0f);
		float speed = input.topSpeed > 1 ? std::fabs(input.speed) / input.topSpeed : 0;
		speed = Clamp(speed, 0.0f, 1.0f);
		float damage = 1.0f - Clamp(input.healthFraction, 0.0f, 1.0f);
		bool redlining = rpm >= 0.96f && load >= 0.85f;
		if (redlining) {
			if (!state.wasRedlining) state.limiterTimer = 0.42f;
			state.limiterTimer += dt;
			if (state.limiterTimer >= 0.72f) {
				state.limiterTimer = 0;
				state.limiterPuff = 1.0f;
			}
		}
		else state.limiterTimer = 0;
		state.wasRedlining = redlining;

		state.pulsePhase += dt * (3.0f + rpm * 5.0f);
		state.pulsePhase -= std::floor(state.pulsePhase);
		float triangle = 1.0f - std::fabs(state.pulsePhase * 2.0f - 1.0f);
		float idlePulse = (1.0f - load) * (0.35f + triangle * 0.65f);

		float smoke;
		if (input.sooty) {
			float steady = (1.0f - load) * (0.48f + idlePulse * 0.34f)
				+ load * 0.08f + damage * 0.60f;
			steady *= 1.0f - speed * 0.45f;
			smoke = steady + state.startPulse
				+ state.loadTransient * 1.35f + state.limiterPuff * 0.70f;
			output.smokeScale = Clamp(smoke, 0.0f, 1.7f);
		}
		else {
			float steady = (1.0f - load) * (0.38f + idlePulse * 0.24f)
				+ damage * 0.55f;
			steady *= 1.0f - speed * 0.65f;
			smoke = steady + state.startPulse * 1.65f
				+ state.loadTransient * 2.15f + state.limiterPuff * 0.90f;
			output.smokeScale = Clamp(smoke, 0.0f, 2.0f);
		}

		float warm = Clamp(state.engineAge / 2.5f, 0.0f, 1.0f);
		output.heatScale = Clamp(0.08f + warm * (0.22f + rpm * 0.16f + load * 0.12f),
			0.001f, 0.58f);
		return output;
	}
}
