#pragma once

#include <cmath>
#include <cstdint>

namespace BicycleCoast {

	enum class Gesture : uint8_t {
		Shoulder,
		Grip
	};

	struct Pose {
		float chest = 0, roll = 0, left = 0, right = 0;

		Pose operator*(float weight) const
		{
			return {chest * weight, roll * weight, left * weight, right * weight};
		}
	};

	struct Key {
		float time;
		Pose pose;
	};

	constexpr Key kShoulder[] = {
		{0, {}},
		{.22f, {.008f, .002f, -.6f, -.3f}},
		{.43f, {.018f, .004f, -1.5f, -1.1f}},
		{.65f, {.014f, -.002f, -.8f, -1.3f}},
		{.82f, {.004f, -.001f, -.2f, -.4f}},
		{1, {}}};
	constexpr Key kGrip[] = {
		{0, {}},
		{.23f, {.002f, -.003f, -.6f, .1f}},
		{.44f, {.004f, -.006f, -1.8f, .2f}},
		{.63f, {.002f, -.004f, -.8f, .1f}},
		{.81f, {0, -.001f, .25f, 0}},
		{1, {}}};
	constexpr unsigned kKeyCount = sizeof(kShoulder) / sizeof(Key);
	static_assert(sizeof(kGrip) == sizeof(kShoulder));
	constexpr float kReturnSeconds = .4f;
	constexpr float kQuietSeconds = 1.5f;

	struct State {
		Pose pose;
		uint32_t random = 0;
		float wait = 0, quiet = 0, time = 0, returning = -1;
		float rate = 1, strength = 1;
		Gesture gesture = Gesture::Shoulder;
		bool playing = false, right = false;
	};

	inline float Ease(float t)
	{
		t = t < 0 ? 0 : t > 1 ? 1
							  : t;
		float value = t * t * t * (t * (t * 6 - 15) + 10);
		return value > 1 ? 1 : value;
	}

	inline Pose Mix(const Pose& a, const Pose& b, float t)
	{
		return {a.chest + (b.chest - a.chest) * t, a.roll + (b.roll - a.roll) * t,
			a.left + (b.left - a.left) * t, a.right + (b.right - a.right) * t};
	}

	inline Pose Sample(Gesture gesture, float phase, bool right)
	{
		if (!std::isfinite(phase) || phase <= 0 || phase >= 1) return {};
		const Key* keys = gesture == Gesture::Shoulder ? kShoulder : kGrip;
		unsigned end = 1;
		while (end + 1 < kKeyCount && phase > keys[end].time) ++end;
		const Key& a = keys[end - 1];
		const Key& b = keys[end];
		Pose pose = Mix(a.pose, b.pose, Ease((phase - a.time) / (b.time - a.time)));
		return right ? Pose{pose.chest, -pose.roll, pose.right, pose.left} : pose;
	}

	inline float Variation(State& s)
	{
		s.random ^= s.random << 13;
		s.random ^= s.random >> 17;
		s.random ^= s.random << 5;
		return (s.random >> 8) / 16777216.0f;
	}

	inline void Step(State& s, float dt, bool eligible, bool ownsPose, uint32_t identity)
	{
		if (!ownsPose) {
			s = State();
			return;
		}
		if (!std::isfinite(dt) || dt <= 0 || dt > .1f) return;
		if (!s.random) {
			s.random = (identity ^ 0x9E3779B9u) * 0x85EBCA6Bu;
			if (!s.random) s.random = 1;
			s.wait = 6 + 5 * Variation(s);
			s.rate = .9f + .2f * Variation(s);
			s.strength = .8f + .2f * Variation(s);
			s.gesture = Variation(s) < .5f ? Gesture::Shoulder : Gesture::Grip;
		}
		if (!eligible) {
			s.quiet = 0;
			if (s.wait < 3) s.wait = 3;
			if (s.playing && s.returning < 0) s.returning = 0;
		} else if (s.quiet < kQuietSeconds) {
			s.quiet += dt;
		} else if (!s.playing) {
			s.wait -= dt;
		}
		if (!s.playing && eligible && s.wait <= 0) {
			s.playing = true;
			s.time = 0;
			s.returning = -1;
			s.right = Variation(s) < .5f;
			s.gesture = s.gesture == Gesture::Shoulder ? Gesture::Grip : Gesture::Shoulder;
			s.wait = 12 + 10 * Variation(s);
		}
		if (!s.playing) return;
		float weight = s.strength;
		if (s.returning >= 0) {
			s.returning += dt;
			weight *= 1 - Ease(s.returning / kReturnSeconds);
			if (s.returning >= kReturnSeconds) s.playing = false;
		}
		s.time += dt * s.rate;
		float duration = s.gesture == Gesture::Shoulder ? 3.6f : 2.8f;
		s.pose = Sample(s.gesture, s.time / duration, s.right) * weight;
		if (s.time >= duration) s.playing = false;
		if (!s.playing) s.pose = {};
	}
}
