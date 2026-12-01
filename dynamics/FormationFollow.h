#pragma once

#include "ReinLaw.h"
#include <cmath>

namespace FormationFollow
{
	constexpr float kUnitsPerMetre = 70.0f;
	constexpr float kSlotCatchupSeconds = 2.0f;
	struct Target
	{
		float x = 0, y = 0;
		float velX = 0, velY = 0;
		bool valid = false;
	};

	struct Feelers
	{
		float left = 1.0f, centre = 1.0f, right = 1.0f;
		bool valid = false;
	};

	struct Tuning
	{
		float leadTimeMax = 0.65f;
		float settleGap = 160.0f;
		float steerGain = 1.8f;
		float steerGainFarScale = 0.45f;
		float farGap = 1400.0f;
		float throttleSteerLift = 0.7f;
		float throttleFloor = 0.25f;
		float avoidGain = 1.1f;
		float avoidBrakeClear = 0.22f;
		float avoidBrake = 0.55f;
		float stuckSpeed = 1.0f;
		float stuckTime = 2.2f;
		float reverseTime = 1.5f;
		float aimSmoothRate = 8.0f;
		//the ride's own turn when it is a living mount
		ReinLaw::Turn turn;
	};

	enum Phase { kFollowing, kReversing };

	struct State
	{
		Phase phase = kFollowing;
		float stuckTime = 0;
		float reverseTime = 0;
		float movingTime = 0;
		float lastSteer = 0;
		float reverseSteer = 0;
		float aimX = 0, aimY = 0;
		unsigned recoveries = 0;
		bool aimValid = false;
		float personWait = 0, passTime = 0, passSide = 0;
	};

	struct Command
	{
		float throttle = 0, brake = 0, reverse = 0, steer = 0;
		float pace = 0;
	};

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : value > high ? high : value;
	}

	inline float WrapPi(float angle)
	{
		while (angle > 3.14159265f) angle -= 6.28318531f;
		while (angle < -3.14159265f) angle += 6.28318531f;
		return angle;
	}

	inline bool Finite(float value) { return std::isfinite(value); }

	inline bool Finite(const Target& target)
	{
		return !target.valid || (Finite(target.x) && Finite(target.y)
			&& Finite(target.velX) && Finite(target.velY));
	}

	inline bool Finite(const Feelers& feelers)
	{
		return !feelers.valid || (Finite(feelers.left) && Finite(feelers.centre)
			&& Finite(feelers.right));
	}

	inline bool Finite(const Tuning& tuning)
	{
		return Finite(tuning.leadTimeMax) && Finite(tuning.settleGap)
			&& Finite(tuning.steerGain) && Finite(tuning.steerGainFarScale)
			&& Finite(tuning.farGap) && Finite(tuning.throttleSteerLift)
			&& Finite(tuning.throttleFloor) && Finite(tuning.avoidGain)
			&& Finite(tuning.avoidBrakeClear) && Finite(tuning.avoidBrake)
			&& Finite(tuning.stuckSpeed) && Finite(tuning.stuckTime)
			&& Finite(tuning.reverseTime) && Finite(tuning.aimSmoothRate) && ReinLaw::Valid(tuning.turn);
	}

	inline Command Step(State& state, float x, float y, float heading,
		float speedMS, float cruiseMS, const Target& target,
		const Feelers& feelers, const Tuning& tuning, float dt, bool held = false,
		bool actionActive = false)
	{
		Command command;
		if (held) {
			state = State();
			return command;
		}
		//paired turns still need steering, but an action's speed lock is not a stall.
		if (actionActive) {
			state.phase = kFollowing;
			state.stuckTime = state.reverseTime = 0;
		}
		if (!Finite(x) || !Finite(y) || !Finite(heading) || !Finite(speedMS)
			|| !Finite(cruiseMS) || !Finite(target) || !Finite(feelers)
			|| !Finite(tuning) || !(dt > 0) || dt > 0.2f)
			return command;
		if (!target.valid) {
			state.aimValid = false;
			command.brake = speedMS > 0.5f ? 1.0f : 0;
			return command;
		}
		if (state.phase == kReversing) {
			state.reverseTime -= dt;
			command.reverse = 0.8f;
			command.steer = state.reverseSteer;
			if (state.reverseTime <= 0) {
				state.phase = kFollowing;
				state.stuckTime = 0;
				state.aimValid = false;
			}
			return command;
		}

		float dx = target.x - x, dy = target.y - y;
		float gap = std::sqrt(dx * dx + dy * dy);
		float targetSpeed = std::sqrt(target.velX * target.velX
			+ target.velY * target.velY) / kUnitsPerMetre;
		float closing = (speedMS + targetSpeed) * (0.5f * kUnitsPerMetre);
		if (closing < kUnitsPerMetre) closing = kUnitsPerMetre;
		float lead = Clamp(gap / closing, 0, tuning.leadTimeMax);
		float rawX = target.x + target.velX * lead;
		float rawY = target.y + target.velY * lead;
		float along = gap;
		if (targetSpeed >= 0.4f) {
			float ux = target.velX / (targetSpeed * kUnitsPerMetre);
			float uy = target.velY / (targetSpeed * kUnitsPerMetre);
			along = dx * ux + dy * uy;
			//an overshot slot slows the follower while it keeps facing along the group
			float forward = (rawX - x) * ux + (rawY - y) * uy;
			if (forward < tuning.settleGap) {
				rawX += ux * (tuning.settleGap - forward);
				rawY += uy * (tuning.settleGap - forward);
			}
		}
		if (!state.aimValid) {
			state.aimX = rawX;
			state.aimY = rawY;
			state.aimValid = true;
		}
		else {
			float blend = Clamp(1.0f - std::exp(-tuning.aimSmoothRate * dt), 0, 1.0f);
			state.aimX += (rawX - state.aimX) * blend;
			state.aimY += (rawY - state.aimY) * blend;
		}
		float aimX = state.aimX - x, aimY = state.aimY - y;
		if (std::fabs(aimX) > 0.01f || std::fabs(aimY) > 0.01f) {
			float error = WrapPi(std::atan2(aimX, aimY) - heading);
			float farMix = tuning.farGap > tuning.settleGap
				? Clamp((gap - tuning.settleGap)
					/ (tuning.farGap - tuning.settleGap), 0, 1.0f) : 0;
			float gain = tuning.steerGain * (1.0f
				+ (tuning.steerGainFarScale - 1.0f) * farMix);
			command.steer = ReinLaw::Reined(tuning.turn) ? ReinLaw::Steer(tuning.turn, error, ReinLaw::Arc(speedMS * 70.0f, error, std::hypot(aimX, aimY))) : Clamp(error * gain, -1.0f, 1.0f);
		}

		float desired = cruiseMS > 0 ? cruiseMS : 0;
		if (targetSpeed >= 0.4f) {
			desired = Clamp(targetSpeed + along / (kUnitsPerMetre * kSlotCatchupSeconds), 0, desired);
		}
		else if (gap < tuning.settleGap && tuning.settleGap > 0) {
			float mix = Clamp(gap / tuning.settleGap, 0, 1.0f);
			desired = targetSpeed + (desired - targetSpeed) * mix;
		}
		if (targetSpeed < 0.4f && gap < tuning.settleGap * 0.5f) desired = 0;
		desired *= Clamp(1.0f - tuning.throttleSteerLift * std::fabs(command.steer), 0, 1);
		command.pace = desired;
		if (speedMS + 0.2f < desired)
			command.throttle = Clamp((desired - speedMS) * 0.6f, 0, 1.0f);
		else if (speedMS > desired + 0.8f)
			command.brake = Clamp((speedMS - desired) * 0.35f, 0, 1.0f);
		float lifted = command.throttle - tuning.throttleSteerLift
			* std::fabs(command.steer) * Clamp(speedMS / 12.0f, 0, 1.0f);
		if (command.throttle > 0 && lifted < tuning.throttleFloor)
			lifted = tuning.throttleFloor;
		if (lifted < command.throttle) command.throttle = Clamp(lifted, 0, 1.0f);

		float demand = command.throttle;
		if (feelers.valid) {
			float left = Clamp(feelers.left, 0, 1.0f);
			float centre = Clamp(feelers.centre, 0, 1.0f);
			float right = Clamp(feelers.right, 0, 1.0f);
			float bias = tuning.avoidGain * (right - left) * (1.0f - centre);
			if (left < tuning.avoidBrakeClear && centre < tuning.avoidBrakeClear
				&& right < tuning.avoidBrakeClear) {
				command.brake = tuning.avoidBrake;
				command.throttle = tuning.throttleFloor;
				command.pace = 0;
				command.steer = Clamp(bias, -1.0f, 1.0f);
			}
			else command.steer = Clamp(command.steer + bias, -1.0f, 1.0f);
		}
		state.lastSteer = command.steer;
		if (speedMS > 2.5f) {
			state.movingTime += dt;
			if (state.movingTime >= 6.0f) {
				state.recoveries = 0;
				state.movingTime = 0;
			}
		}
		else state.movingTime = 0;
		if (!actionActive && demand > 0.3f && speedMS < tuning.stuckSpeed) {
			state.stuckTime += dt;
			if (state.stuckTime >= tuning.stuckTime) {
				state.recoveries++;
				state.phase = kReversing;
				state.reverseTime = tuning.reverseTime;
				state.reverseSteer = std::fabs(state.lastSteer) > 0.15f
					? -state.lastSteer : (state.recoveries & 1 ? -0.75f : 0.75f);
			}
		}
		else if (state.stuckTime > 0) state.stuckTime -= dt;
		return command;
	}
}
