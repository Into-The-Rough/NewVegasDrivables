#pragma once

#include "LivingMount.h"

namespace Drivables::MountSwimPolicy {
	inline float Speed(float value)
	{
		return std::isfinite(value) && value > 0 ? LivingMount::Clamp(value, 1, 1000) : 120.0f;
	}

	inline float Multiplier(float value)
	{
		return std::isfinite(value) ? LivingMount::Clamp(value, 1, 2) : 1.5f;
	}

	inline LivingMount::Output Step(LivingMount::State& state, LivingMount::Params params,
		LivingMount::Input command, float normalSpeed, float sprintMultiplier, float dt)
	{
		float normal = Speed(normalSpeed);
		float forward = normal * (command.sprint && command.forward > 0.05f ? Multiplier(sprintMultiplier) : 1);
		params.topSpeed = forward;
		params.reverseSpeed = normal * 0.5f;
		params.runThreshold = params.canterThreshold = params.gallopThreshold = params.sprintThreshold = 0;
		state.speed = std::isfinite(state.speed) ? LivingMount::Clamp(state.speed, -params.reverseSpeed, forward) : 0;
		state.running = state.cantering = state.galloping = state.sprinting = false;
		command.cap = forward;
		auto out = LivingMount::Step(state, params, command, normal, dt);
		out.animationGroup = LivingMount::kIdleGroup;
		out.animationFrequency = 1;
		out.pivot = 0;
		return out;
	}

	inline float Frequency(float speed, float normalSpeed)
	{
		return std::isfinite(speed) && speed > 0 ? LivingMount::Clamp(speed / Speed(normalSpeed), 1, 2) : 1;
	}
}
