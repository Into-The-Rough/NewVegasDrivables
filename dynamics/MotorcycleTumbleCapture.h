#pragma once
#include <cmath>
#include <cstdint>

namespace MotorcycleTumbleCapture {
	enum Flag : uint32_t {
		kAirborne = 1,
		kClearAir = 2,
		kNearGround = 4,
		kSupport = 8,
		kBodyTouch = 16,
		kRelease = 32,
		kRollover = 64,
		kBalanceRelease = 128
	};

	enum Reason : uint32_t {
		kForwardTip = 1,
		kInverted = 2,
		kRiderRelease = 4,
		kHullRollover = 8
	};

	struct Sample {
		uint32_t vehicle = 0, body = 0, frame = 0, flags = 0, event = 0;
		float time = 0, dt = 0;
		float pitch = 0, roadPitch = 0, pitchRate = 0, visualPitch = 0;
		float up = 1, supportUp = 1, tippedTime = 0, touchAge = 0;
		float speed = 0, throttle = 0, brake = 0, reverse = 0, airInput = 0, airDelta = 0;
		float support[2] = {}, spring[2] = {}, angular[3] = {}, linear[3] = {};
	};

	struct Capture {
		static constexpr unsigned kCapacity = 256, kHistory = 64;
		Sample samples[kCapacity];
		unsigned head = 0, count = 0;
		uint32_t vehicle = 0, body = 0, previousFlags = 0, previousFrame = 0, reason = 0;
		float clock = 0, triggerTime = 0, lastSeen = 0, lastSample = -1, cooldown = 0;
		bool triggered = false, ready = false;

		const Sample& At(unsigned index) const { return samples[(head + kCapacity - count + index) % kCapacity]; }

		void Advance(float dt)
		{
			if (!std::isfinite(dt) || dt <= 0) return;
			clock += dt < 1 ? dt : 1;
			if (triggered && (clock - triggerTime >= 2 || clock - lastSeen > .2f)) ready = true;
		}

		void Offer(Sample sample)
		{
			if (ready || !sample.vehicle || !sample.body) return;
			if (vehicle != sample.vehicle || body != sample.body || sample.frame < previousFrame || clock - lastSeen > .2f) {
				if (triggered) {
					ready = true;
					return;
				}
				head = count = 0;
				lastSample = -1;
				vehicle = sample.vehicle;
				body = sample.body;
			}
			previousFrame = sample.frame;
			lastSeen = clock;
			bool changed = sample.flags != previousFlags;
			previousFlags = sample.flags;
			bool fire = false;
			if (!triggered && clock >= cooldown) {
				if (std::isfinite(sample.roadPitch) && std::isfinite(sample.pitchRate)
					&& sample.roadPitch < -45 && sample.pitchRate < -35) reason |= kForwardTip;
				if (std::isfinite(sample.supportUp) && sample.supportUp < .3f) reason |= kInverted;
				if (sample.flags & (kRelease | kBalanceRelease)) reason |= kRiderRelease;
				if (sample.flags & kRollover) reason |= kHullRollover;
				if (reason) {
					triggered = fire = true;
					triggerTime = clock;
				}
			}
			if (!fire && !changed && clock - lastSample < 1.0f / 30) return;
			sample.time = lastSample = clock;
			samples[head] = sample;
			head = (head + 1) % kCapacity;
			if (count < (triggered ? kCapacity : kHistory)) ++count;
			if (count == kCapacity) ready = true;
		}

		void Finish()
		{
			head = count = 0;
			vehicle = body = previousFlags = previousFrame = reason = 0;
			triggered = ready = false;
			lastSample = -1;
			cooldown = clock + 5;
		}
	};
}
