#pragma once

#include "MountedMelee.h"
#include <cmath>

namespace Drivables::MountedMelee {
	enum class Stage : uint8_t { Idle, AwaitingPose, Playing, Releasing };

	struct SwingState {
		Stage stage = Stage::Idle;
		uint32_t serial = 0, sequenceEpoch = 0;
		uint32_t riderRefID = 0, mountID = 0, weaponID = 0, rideGeneration = 0;
		float wait = 0, elapsed = 0, duration = 0, strikeTime = 0, bufferAge = 0;
		bool consumed = false, buffered = false, bufferedLeft = false;
	};

	struct Tick {
		bool strike = false, release = false, finished = false, invalid = false;
	};

	constexpr float kAwaitPoseSeconds = 0.35f;
	constexpr float kBufferSeconds = 0.50f;
	constexpr float kBufferPhase = 0.65f;
	constexpr float kMaximumInterval = 0.25f;
	constexpr float kReleaseSeconds = 0.50f;

	inline bool ValidTime(float dt)
	{
		return std::isfinite(dt) && dt >= 0 && dt <= kMaximumInterval;
	}

	inline Tick Advance(SwingState& state, const PoseStatus& pose, float dt,
		bool pressed, bool left, bool bufferEnabled)
	{
		Tick tick;
		if (!ValidTime(dt) || pose.serial != state.serial
			|| pose.state == PoseState::Lost) {
			tick.invalid = true;
			return tick;
		}
		if (!bufferEnabled) state.buffered = false;
		if (state.buffered) {
			state.bufferAge += dt;
			if (state.bufferAge > kBufferSeconds) state.buffered = false;
		}
		if (state.stage == Stage::Releasing) {
			state.wait += dt;
			tick.finished = pose.state == PoseState::Released;
			tick.invalid = !tick.finished && state.wait > kReleaseSeconds;
			return tick;
		}
		if (state.stage == Stage::AwaitingPose) {
			state.wait += dt;
			if (state.wait > kAwaitPoseSeconds) {
				tick.invalid = true;
				return tick;
			}
		}
		if (pose.state != PoseState::Playing) {
			tick.invalid = state.stage != Stage::AwaitingPose
				|| pose.state != PoseState::Pending;
			return tick;
		}
		if (!pose.sequenceEpoch || !std::isfinite(pose.duration) || pose.duration <= 0
			|| !std::isfinite(pose.elapsed) || pose.elapsed < 0
			|| !std::isfinite(pose.strikeTime) || pose.strikeTime <= 0
			|| pose.strikeTime >= pose.duration || pose.elapsed > pose.duration + 0.05f) {
			tick.invalid = true;
			return tick;
		}
		if (state.stage == Stage::AwaitingPose) {
			state.stage = Stage::Playing;
			state.sequenceEpoch = pose.sequenceEpoch;
			state.duration = pose.duration;
			state.strikeTime = pose.strikeTime;
			state.elapsed = pose.elapsed;
			//a queued pose first seen after the contact cannot deal a retroactive hit
			state.consumed = pose.elapsed >= pose.strikeTime;
		} else if (state.sequenceEpoch != pose.sequenceEpoch
			|| std::fabs(state.duration - pose.duration) > 0.001f
			|| std::fabs(state.strikeTime - pose.strikeTime) > 0.001f
			|| pose.elapsed + 0.001f < state.elapsed
			|| pose.elapsed - state.elapsed > kMaximumInterval) {
			tick.invalid = true;
			return tick;
		}
		if (!state.consumed && state.elapsed < state.strikeTime
			&& pose.elapsed >= state.strikeTime) {
			state.consumed = true;
			tick.strike = true;
		}
		state.elapsed = pose.elapsed;
		if (bufferEnabled && pressed && !state.buffered
			&& pose.elapsed / pose.duration >= kBufferPhase) {
			state.buffered = true;
			state.bufferedLeft = left;
			state.bufferAge = 0;
		}
		if (pose.elapsed + 0.001f >= pose.duration) {
			state.stage = Stage::Releasing;
			state.wait = 0;
			tick.release = true;
		}
		return tick;
	}
}
