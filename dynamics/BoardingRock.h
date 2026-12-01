#pragma once

#include <cmath>

namespace BoardingRock
{
	constexpr float kDuration = 3.0f;
	constexpr float kBounceDelay = 0.75f;
	constexpr float kStrength = 3.0f;
	constexpr float kTravel = 1.5f * kStrength;
	constexpr float kLateralTravel = 0.35f * kStrength;
	constexpr float kMargin = 0.05f;

	struct Spring { float position = 0, velocity = 0; };
	struct State
	{
		Spring heave, pitch, roll;
		float remaining = 0;
		float repeatAfter = 0, repeatHeave = 0, repeatPitch = 0, repeatRoll = 0;
	};

	inline float Clamp(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

	inline void SeatChange(State& state, float mass, float forward, float left,
		float halfLength, float halfTrack, bool leaving)
	{
		if (!std::isfinite(mass) || mass <= 0 || !std::isfinite(forward)
			|| !std::isfinite(left) || !std::isfinite(halfLength) || halfLength <= 0
			|| !std::isfinite(halfTrack) || halfTrack <= 0) return;
		//a nominal adult; mass changes the visual impulse, never the havok body
		float impulse = Clamp(1200 / mass, 0.15f, 1.5f) * (leaving ? kStrength : -kStrength);
		state.heave.velocity = Clamp(state.heave.velocity + impulse * 12, -24 * kStrength, 24 * kStrength);
		state.pitch.velocity = Clamp(state.pitch.velocity
			- impulse * Clamp(forward / halfLength, -1, 1) * 4 / halfLength, -0.12f * kStrength, 0.12f * kStrength);
		state.roll.velocity = Clamp(state.roll.velocity
			+ impulse * Clamp(left / halfTrack, -1, 1) * 4 / halfTrack, -0.16f * kStrength, 0.16f * kStrength);
		state.repeatHeave = Clamp(state.repeatHeave + impulse * 12, -24 * kStrength, 24 * kStrength);
		state.repeatPitch = Clamp(state.repeatPitch
			- impulse * Clamp(forward / halfLength, -1, 1) * 4 / halfLength, -0.12f * kStrength, 0.12f * kStrength);
		state.repeatRoll = Clamp(state.repeatRoll
			+ impulse * Clamp(left / halfTrack, -1, 1) * 4 / halfTrack, -0.16f * kStrength, 0.16f * kStrength);
		state.repeatAfter = kBounceDelay;
		state.remaining = kDuration;
	}

	inline void Step(Spring& spring, float dt, float omega)
	{
		constexpr float zeta = 0.45f;
		float decay = omega * zeta, frequency = omega * std::sqrt(1 - zeta * zeta);
		float sine = std::sin(frequency * dt), cosine = std::cos(frequency * dt);
		float envelope = std::exp(-decay * dt);
		float p = spring.position, v = spring.velocity;
		spring.position = envelope * (p * cosine + (v + decay * p) * sine / frequency);
		spring.velocity = envelope * (v * cosine - (decay * v + omega * omega * p) * sine / frequency);
	}

	inline void Update(State& state, float dt, float rideFrequency)
	{
		if (!std::isfinite(dt) || dt <= 0 || state.remaining <= 0) return;
		if (dt >= state.remaining) { state = {}; return; }
		state.remaining -= dt;
		//slow enough for the two bounces to read as separate movements
		float frequency = std::isfinite(rideFrequency) && rideFrequency > 0
			? Clamp(rideFrequency * 0.6f, 0.8f, 1.2f) : 1.0f;
		float omega = frequency * 6.2831853f;
		auto step = [&](float seconds) {
			Step(state.heave, seconds, omega);
			Step(state.pitch, seconds, omega);
			Step(state.roll, seconds, omega);
		};
		float first = state.repeatAfter > 0 && state.repeatAfter < dt ? state.repeatAfter : dt;
		step(first);
		if (state.repeatAfter > 0) {
			state.repeatAfter -= first;
			if (state.repeatAfter <= 0) {
				state.heave.velocity = Clamp(state.heave.velocity + state.repeatHeave, -24 * kStrength, 24 * kStrength);
				state.pitch.velocity = Clamp(state.pitch.velocity + state.repeatPitch, -0.12f * kStrength, 0.12f * kStrength);
				state.roll.velocity = Clamp(state.roll.velocity + state.repeatRoll, -0.16f * kStrength, 0.16f * kStrength);
				state.repeatHeave = state.repeatPitch = state.repeatRoll = 0;
			}
		}
		if (dt > first) step(dt - first);
	}

	inline float TravelGain(float before, float after, float down, float up,
		float lateral, float displacement)
	{
		if (!std::isfinite(before) || !std::isfinite(after) || !std::isfinite(down)
			|| !std::isfinite(up) || !std::isfinite(lateral) || !std::isfinite(displacement)
			|| down < 0 || up < 0 || lateral < 0 || displacement < 0) return 0;
		//a corner at a stop may unload and return, but never move farther through it
		float low = before < -down + kMargin ? before : -down + kMargin;
		float high = before > up - kMargin ? before : up - kMargin;
		constexpr float tolerance = 0.005f;
		if (before < -down - tolerance || before > up + tolerance) return 0;
		float gain = 1, delta = after - before;
		auto limit = [&](float room, float movement) {
			if (movement > room) gain = Clamp(room / movement, 0, gain);
		};
		limit(delta > 0 ? high + tolerance - before : before - low + tolerance, std::fabs(delta));
		limit(kTravel, std::fabs(delta));
		limit(kLateralTravel, lateral);
		limit(kTravel, displacement);
		return gain;
	}

	inline bool TravelAllowed(float before, float after, float down, float up,
		float lateral, float displacement)
	{
		return TravelGain(before, after, down, up, lateral, displacement) >= 1;
	}
}
