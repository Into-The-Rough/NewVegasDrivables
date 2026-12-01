#pragma once

#include <cmath>

namespace HorseStamina
{
	constexpr float kFatigueEnterFraction = 0.30f;
	constexpr float kFatigueClearFraction = 0.35f;
	constexpr float kExhaustedBreathCooldown = 10.5f;
	constexpr float kExhaustedRefusalDelay = 8.5f;
	constexpr float kCueSeparation = 2.25f;
	constexpr float kBreathCooldownMin = 11.0f;
	constexpr float kRefusalCooldownMin = 7.0f;

	struct State
	{
		float current = 0;
		float restSeconds = 0;
		float breathCueCooldown = 0;
		float refusalCueCooldown = 0;
		float effortSeconds = 0;
		unsigned int cueCycle = 0;
		bool exhausted = false;
		bool initialized = false;
		bool fatigueCues = false;
		bool recoveryCues = false;
		bool settlingSnort = false;
	};

	struct Params
	{
		float drainLow = 0.03f;
		float drainHigh = 0.08f;
		float regenIdle = 0.06f;
		float regenMoving = 0.03f;
		float regenDelay = 1.5f;
		float resumeFraction = 0.25f;
	};

	struct Input
	{
		float current = 0;
		float maximum = 0;
		float speed = 0;
		float normalTop = 0;
		float sprintTop = 0;
		float walkTop = 0;
		float forward = 0;
		float dt = 0;
		bool sprintRequested = false;
		bool grounded = false;
		bool swimming = false;
		bool actionLocked = false;
		bool panic = false;
		bool recoverySounds = true;
		float trotTop = 0;		//above it a canter regenerates at half the moving rate
		bool swimSprint = false;
		float swimDrain = 0;
	};

	struct Output
	{
		float delta = 0;
		float current = 0;
		float fraction = 1;
		bool sprintAllowed = true;
		bool becameExhausted = false;
		bool recovered = false;
		bool valid = false;
	};

	struct CueOutput
	{
		unsigned int breathVariant = 0;
		bool shortBreath = false;
		bool longBreath = false;
		bool refusal = false;
		bool snort = false;
		bool recovery = false;
		float gain = 1;
	};

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : value > high ? high : value;
	}

	inline float SafeRate(float value, float fallback)
	{
		return std::isfinite(value) && value >= 0 ? value : fallback;
	}

	inline Params Sanitize(const Params& source)
	{
		Params p;
		p.drainLow = Clamp(SafeRate(source.drainLow, p.drainLow), 0, 1);
		p.drainHigh = Clamp(SafeRate(source.drainHigh, p.drainHigh), 0, 1);
		if (p.drainHigh < p.drainLow) p.drainHigh = p.drainLow;
		p.regenIdle = Clamp(SafeRate(source.regenIdle, p.regenIdle), 0, 1);
		p.regenMoving = Clamp(SafeRate(source.regenMoving, p.regenMoving), 0, 1);
		p.regenDelay = Clamp(SafeRate(source.regenDelay, p.regenDelay), 0, 60);
		p.resumeFraction = std::isfinite(source.resumeFraction)
			? Clamp(source.resumeFraction, 0, 1) : p.resumeFraction;
		return p;
	}

	inline Params RaceParams(const Params& source)
	{
		Params p = Sanitize(source);
		p.drainLow *= 0.5f;
		p.drainHigh *= 0.5f;
		p.regenMoving *= 2.0f;
		return p;
	}

	inline void Begin(State& state, float current, float maximum)
	{
		state = State();
		if (std::isfinite(current) && std::isfinite(maximum) && maximum > 0) {
			state.current = Clamp(current, 0, maximum);
			state.exhausted = state.current <= maximum * 0.001f;
			state.initialized = true;
		}
	}

	inline Output Step(State& state, const Params& source, const Input& input)
	{
		Output out;
		out.sprintAllowed = input.sprintRequested;
		if (!std::isfinite(input.current) || !std::isfinite(input.maximum)
			|| input.maximum <= 0) {
			state = State();
			return out;
		}

		Params p = Sanitize(source);
		float maximum = input.maximum;
		float current = Clamp(input.current, 0, maximum);
		float dt = std::isfinite(input.dt) && input.dt > 0
			? (input.dt < 0.25f ? input.dt : 0.25f) : 0;
		float speed = std::isfinite(input.speed) ? std::fabs(input.speed) : 0;
		float normalTop = std::isfinite(input.normalTop) && input.normalTop > 0
			? input.normalTop : 0;
		float sprintTop = std::isfinite(input.sprintTop) && input.sprintTop > normalTop
			? input.sprintTop : normalTop + 1.0f;
		float walkTop = std::isfinite(input.walkTop) && input.walkTop > 0
			? input.walkTop : normalTop;
		float forward = std::isfinite(input.forward) ? input.forward : 0;
		bool sprintIntent = input.sprintRequested && forward > 0.05f;

		out.valid = true;
		out.current = current;
		out.fraction = Clamp(current / maximum, 0, 1);
		if (state.exhausted) out.sprintAllowed = false;

		bool swimEffort = input.swimming && input.swimSprint;
		bool canStrain = sprintIntent && (swimEffort || (input.grounded && !input.swimming))
			&& !input.actionLocked;
		//strain is speed above the free gait, a held rein below it costs nothing
		bool straining = canStrain && speed > normalTop + 0.5f;
		bool draining = straining && !state.exhausted;
		if (draining && dt > 0) {
			float effort = Clamp((speed - normalTop) / (sprintTop - normalTop), 0, 1);
			float rate = p.drainLow + (p.drainHigh - p.drainLow) * effort * effort;
			if (swimEffort) rate = Clamp(SafeRate(input.swimDrain, 0.03f), 0, 1) * effort;
			out.delta = -(maximum * rate * dt);
			if (out.delta < -current) out.delta = -current;
			current += out.delta;
			state.restSeconds = 0;
			if (current <= maximum * 0.001f) {
				out.delta -= current;
				current = 0;
				state.exhausted = true;
				out.sprintAllowed = false;
				out.becameExhausted = true;
			}
		}
		else {
			bool blocksRest = straining || !input.grounded || input.swimming
				|| input.actionLocked || input.panic;
			if (blocksRest) state.restSeconds = 0;
			else if (dt > 0) {
				state.restSeconds += dt;
				if (state.restSeconds > p.regenDelay) {
					float rate = speed <= walkTop + 0.5f ? p.regenIdle
						: input.trotTop > 0 && speed > input.trotTop + 0.5f ? p.regenMoving * 0.5f : p.regenMoving;
					out.delta = maximum * rate * dt;
					if (out.delta > maximum - current) out.delta = maximum - current;
					current += out.delta;
				}
			}
		}

		out.current = Clamp(current, 0, maximum);
		out.fraction = Clamp(out.current / maximum, 0, 1);
		state.current = out.current;
		state.initialized = true;
		if (state.exhausted && !straining
			&& out.fraction >= p.resumeFraction) {
			state.exhausted = false;
			out.recovered = true;
		}
		if (state.exhausted) out.sprintAllowed = false;
		return out;
	}

	inline CueOutput StepCues(State& state, const Input& input,
		const Output& stamina)
	{
		CueOutput out;
		if (!stamina.valid) return out;
		float dt = std::isfinite(input.dt) && input.dt > 0
			? (input.dt < 0.25f ? input.dt : 0.25f) : 0;
		if (dt <= 0) return out;
		state.breathCueCooldown = state.breathCueCooldown > dt
			? state.breathCueCooldown - dt : 0;
		state.refusalCueCooldown = state.refusalCueCooldown > dt
			? state.refusalCueCooldown - dt : 0;
		bool sprintIntent = input.sprintRequested && input.forward > 0.05f;
		if (sprintIntent && stamina.delta < 0)
			state.effortSeconds = Clamp(state.effortSeconds + dt, 0, 3);
		if (!sprintIntent && state.effortSeconds >= 3 && stamina.fraction < 0.90f
			&& input.recoverySounds) state.recoveryCues = true;
		if (!sprintIntent) state.effortSeconds = 0;
		if (sprintIntent || !input.recoverySounds) {
			state.recoveryCues = false;
			state.settlingSnort = false;
		}
		if (stamina.recovered || stamina.fraction > kFatigueClearFraction) {
			state.fatigueCues = false;
		}
		if (sprintIntent && stamina.fraction <= kFatigueEnterFraction)
			state.fatigueCues = true;
		bool clearToPlay = input.grounded && !input.swimming
			&& !input.actionLocked && !input.panic;
		if (!clearToPlay) return out;
		if (stamina.becameExhausted) {
			state.fatigueCues = true;
			state.breathCueCooldown = kExhaustedBreathCooldown;
			state.refusalCueCooldown = kExhaustedRefusalDelay;
			out.longBreath = true;
			return out;
		}
		if (state.recoveryCues) {
			out.recovery = true;
			if (stamina.fraction >= 0.98f) state.settlingSnort = true;
			if (state.breathCueCooldown > 0) return out;
			if (state.settlingSnort) {
				state.recoveryCues = state.settlingSnort = false;
				state.breathCueCooldown = kCueSeparation;
				out.snort = true;
				out.gain = 0.55f;
				return out;
			}
			out.longBreath = stamina.fraction < 0.30f;
			out.shortBreath = !out.longBreath;
			out.breathVariant = state.cueCycle++ & 1u;
			out.gain = 0.30f + 0.70f * (1.0f - Clamp(stamina.fraction, 0, 1));
			//the longest recording is 7.184 seconds; every gap outlasts its clip
			state.breathCueCooldown = out.longBreath ? 8.5f
				: 5.0f + 6.0f * Clamp(stamina.fraction, 0, 1);
			state.refusalCueCooldown = state.breathCueCooldown;
			return out;
		}
		if (!state.fatigueCues) return out;
		if (state.exhausted && sprintIntent && state.refusalCueCooldown <= 0) {
			out.refusal = true;
			state.refusalCueCooldown = kRefusalCooldownMin
				+ (float)((state.cueCycle * 29u) % 7u) * 0.5f;
			if (state.breathCueCooldown < kCueSeparation)
				state.breathCueCooldown = kCueSeparation;
			state.cueCycle++;
			return out;
		}
		if (state.breathCueCooldown <= 0) {
			out.shortBreath = true;
			out.breathVariant = state.cueCycle & 1u;
			state.breathCueCooldown = kBreathCooldownMin
				+ (float)((state.cueCycle * 37u) % 7u) * 0.5f;
			if (state.refusalCueCooldown < kCueSeparation)
				state.refusalCueCooldown = kCueSeparation;
			state.cueCycle++;
		}
		return out;
	}

	inline float RestoredCurrent(float current, float maximum, float restedBefore,
		float elapsed, const Params& source)
	{
		if (!std::isfinite(current) || !std::isfinite(maximum) || maximum <= 0)
			return current;
		Params p = Sanitize(source);
		float before = std::isfinite(restedBefore) && restedBefore > 0 ? restedBefore : 0;
		float away = std::isfinite(elapsed) && elapsed > 0 ? elapsed : 0;
		float recoverSeconds = before + away - p.regenDelay;
		if (recoverSeconds <= 0) return Clamp(current, 0, maximum);
		return Clamp(current + maximum * p.regenIdle * recoverSeconds, 0, maximum);
	}
}
