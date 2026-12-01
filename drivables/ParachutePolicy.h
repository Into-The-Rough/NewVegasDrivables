#pragma once

#include <cmath>

namespace ParachutePolicy
{
	constexpr float kExitGrace = 0.75f;
	constexpr float kOpenSinkSpeed = 3.5f;
	constexpr float kOpenFastSinkSpeed = 8.0f;
	constexpr float kOpenFastSinkResponse = 18.0f;
	constexpr float kOpenHorizontalSpeed = 13.0f;
	constexpr float kOpenSteerResponse = 18.0f;
	constexpr float kOpenReleaseResponse = 6.0f;
	constexpr float kFlareHeight = 5.0f;
	constexpr float kFlareSinkSpeed = 1.5f;
	constexpr float kFlareResponse = 4.0f;
	constexpr float kFlareBrakeResponse = 18.0f;
	constexpr float kFlareMinimumPull = 0.25f;
	constexpr float kFreefallSinkSpeed = 20.0f;
	constexpr float kDiveSinkSpeed = 36.0f;
	constexpr float kFreefallVerticalResponse = 20.0f;
	constexpr float kFreefallHorizontalSpeed = 12.0f;
	constexpr float kFreefallSteerResponse = 7.0f;
	constexpr float kFreefallReleaseResponse = 1.5f;
	constexpr float kCanopyWindMinimumBirths = 1.0f;
	constexpr float kCanopyWindMaximumBirths = 5.0f;
	constexpr float kCanopyWindStartSpeed = 2.0f;
	constexpr float kCanopyWindFullSpeed = 12.0f;

	struct HorizontalVelocity
	{
		float x = 0;
		float y = 0;
	};

	inline float FlareDemand(float pull, float height)
	{
		if (!std::isfinite(pull) || !std::isfinite(height)
			|| pull < kFlareMinimumPull || height < 0 || height > kFlareHeight) return 0;
		return pull > 1.0f ? 1.0f : pull;
	}

	inline float StepFlare(float amount, float demand, float dt)
	{
		if (!std::isfinite(demand) || demand <= 0 || !std::isfinite(dt) || dt <= 0) return 0;
		if (!std::isfinite(amount) || amount < 0) amount = 0;
		if (demand > 1.0f) demand = 1.0f;
		float next = amount + kFlareResponse * dt;
		return next > demand ? demand : next;
	}

	inline float CanopyWindBirths(float speed)
	{
		if (!std::isfinite(speed)) return 0;
		float strength = (speed - kCanopyWindStartSpeed)
			/ (kCanopyWindFullSpeed - kCanopyWindStartSpeed);
		if (strength < 0) strength = 0;
		else if (strength > 1) strength = 1;
		return kCanopyWindMinimumBirths
			+ (kCanopyWindMaximumBirths - kCanopyWindMinimumBirths) * strength;
	}

	inline HorizontalVelocity SteerHorizontal(HorizontalVelocity velocity,
		float inputX, float inputY, float targetSpeed, float steerResponse,
		float releaseResponse, float dt)
	{
		if (!std::isfinite(velocity.x) || !std::isfinite(velocity.y)
			|| !std::isfinite(inputX) || !std::isfinite(inputY)
			|| !std::isfinite(dt) || dt <= 0) return velocity;
		float input = std::sqrt(inputX * inputX + inputY * inputY);
		if (input > 1.0f) {
			inputX /= input;
			inputY /= input;
			input = 1.0f;
		}
		HorizontalVelocity target;
		if (input > 0.001f) {
			target.x = inputX / input * targetSpeed * input;
			target.y = inputY / input * targetSpeed * input;
		}
		float dx = target.x - velocity.x;
		float dy = target.y - velocity.y;
		float distance = std::sqrt(dx * dx + dy * dy);
		float response = input > 0.001f ? steerResponse : releaseResponse;
		float step = response * dt;
		if (distance <= step || distance < 0.0001f) return target;
		velocity.x += dx / distance * step;
		velocity.y += dy / distance * step;
		return velocity;
	}

	inline float RecoverDescent(float velocity, float cap, float response, float dt)
	{
		if (!std::isfinite(velocity) || !std::isfinite(dt) || dt <= 0
			|| cap <= 0 || response <= 0) return velocity;
		float limit = -cap;
		if (velocity >= limit) return velocity;
		velocity += response * dt;
		return velocity > limit ? limit : velocity;
	}

	inline float IncreaseDescent(float velocity, float cap, float response, float dt)
	{
		if (!std::isfinite(velocity) || !std::isfinite(dt) || dt <= 0
			|| cap <= 0 || response <= 0) return velocity;
		float limit = -cap;
		if (velocity <= limit) return velocity;
		velocity -= response * dt;
		return velocity < limit ? limit : velocity;
	}

	struct FallState
	{
		bool armed = false;
		bool airborneSeen = false;
		float grace = 0;
	};
	enum EndReason { kContinue, kLanded, kNoController, kWater, kNoAirborneHandoff };

	inline void Arm(FallState& st, bool alreadyAirborne)
	{
		st.armed = true;
		st.airborneSeen = alreadyAirborne;
		st.grace = kExitGrace;
	}

	inline EndReason Update(const FallState& st, bool hasController,
		bool unsupported, bool swimming, float dt, FallState& next)
	{
		next = st;
		if (!st.armed) return kContinue;
		EndReason end = kContinue;
		if (!hasController) end = kNoController;
		else if (swimming) end = kWater;
		else if (unsupported) next.airborneSeen = true;
		else if (st.airborneSeen) end = kLanded;
		else {
			//the first controller sample can still be the supported riding pose
			next.grace -= std::isfinite(dt) && dt > 0 ? dt : kExitGrace;
			if (next.grace <= 0) end = kNoAirborneHandoff;
		}
		if (end != kContinue) next = FallState();
		return end;
	}

	inline bool Freefall(const FallState& st, bool unsupported, float fallTime)
	{
		return st.armed && st.airborneSeen && unsupported
			&& std::isfinite(fallTime) && fallTime > 0.4f;
	}
}
