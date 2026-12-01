#pragma once

#include <cmath>

namespace HopperDynamics
{
	struct State
	{
		float cooldown = 0;
		float groundedTime = 0;
		float yawRate = 0;
		float stallTime = 0;
		bool flightActive = false;
		bool airborneSeen = false;
		bool launched = false;
		bool wasGrounded = true;
		bool commanded = false;
		bool kick = false;
		bool touchdown = false;
		bool contact = false;
		float kickDeltaV = 0;
	};

	//the hop is the only drive: a launch throws the body this far towards the commanded
	//speed, flight keeps what it has, contact bleeds it
	constexpr float kLaunchGain = 0.6f;
	constexpr float kGroundFriction = 25.0f;
	constexpr float kTouchdownGrip = 0.35f;
	struct Locomotion {
		bool kick = false;
		bool touchdown = false;
		bool contact = false;
		float launchGain = kLaunchGain;
		float groundFriction = kGroundFriction;
		float touchdownGrip = kTouchdownGrip;
	};

	constexpr float kGroundSettleTime = 0.08f;
	//a flight that never lifts off is released after the hopper sits still this long
	constexpr float kFlightStallTime = 0.6f;
	constexpr float kStillPlanarSpeed = 0.5f;
	constexpr float kStillVerticalSpeed = 0.75f;
	constexpr float kParkGroundGap = 14.0f;
	constexpr float kLowExitHeight = 200.0f;
	constexpr float kChargeLaunchFloor = 0.7f;
	constexpr float kChargeLaunchGain = 1.3f;
	//landings up to this multiple of the fullest charged launch are the hop's own gait
	constexpr float kRoutineLandingMargin = 1.25f;

	struct PlanarMotion
	{
		float forward = 0;
		float left = 0;
		float yawRate = 0;
		float headingDelta = 0;
	};

	struct AngularMotion
	{
		float x = 0;
		float y = 0;
		float z = 0;
	};

	constexpr float kMinimumSteeringWheelbase = 1.5f;
	constexpr float kReferenceSteeringWheelbase = 0.78f;
	constexpr float kMaximumSteeringScale = 2.5f;
	constexpr float kMaximumSteeringAngle = 0.55f;
	constexpr float kMaximumYawRate = 0.9f;
	constexpr float kYawAcceleration = 3.0f;
	//full lock turns on the spot at the yaw cap, fading into the steering yaw by kPivotFadeSpeed
	constexpr float kPivotFadeSpeed = 1.5f;
	constexpr float kRightingGain = 6.0f;
	constexpr float kRightingRate = 2.5f;

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : (value > high ? high : value);
	}

	inline float JumpHeight(float speed)
	{
		if (!std::isfinite(speed) || speed <= 0) return 0;
		return speed * speed / (2.0f * 9.81f);
	}

	inline float SteeringScale(float wheelbase)
	{
		if (!std::isfinite(wheelbase) || wheelbase <= 0) return 1.0f;
		return Clamp(kReferenceSteeringWheelbase / wheelbase,
			1.0f, kMaximumSteeringScale);
	}

	inline float Approach(float value, float target, float step)
	{
		if (value < target) return value + step < target ? value + step : target;
		return value - step > target ? value - step : target;
	}

	inline float ChargedLaunch(float hopVelocity, float charge)
	{
		return hopVelocity * (kChargeLaunchFloor + kChargeLaunchGain * charge);
	}

	inline float RoutineLandingSpeed(float hopVelocity)
	{
		if (!std::isfinite(hopVelocity) || hopVelocity <= 0) return 0;
		return ChargedLaunch(hopVelocity, 1.0f) * kRoutineLandingMargin;
	}

	inline bool RoutineLanding(float hopVelocity, float landingSpeed)
	{
		return std::isfinite(landingSpeed)
			&& std::fabs(landingSpeed) <= RoutineLandingSpeed(hopVelocity);
	}

	//a contact this close to vertical is a landing rather than a wall
	constexpr float kLandingNormalZ = 0.7f;

	inline bool QuietContact(float speed, float normalZ, float ceiling)
	{
		return std::isfinite(speed) && std::isfinite(normalZ) && std::isfinite(ceiling)
			&& std::fabs(normalZ) >= kLandingNormalZ && std::fabs(speed) <= ceiling;
	}

	inline bool Still(float forward, float sideways, float vertical)
	{
		return std::isfinite(forward) && std::isfinite(sideways) && std::isfinite(vertical)
			&& forward * forward + sideways * sideways <= kStillPlanarSpeed * kStillPlanarSpeed
			&& std::fabs(vertical) <= kStillVerticalSpeed;
	}

	inline bool LowExitHeight(bool groundValid, float highestGroundGap)
	{
		return groundValid && std::isfinite(highestGroundGap) && highestGroundGap < kLowExitHeight;
	}

	//a hopper left off the ground or still moving must drop under physics instead of keyframing in mid-air
	inline bool NeedsExitSettle(bool flightActive, bool airborne, bool rollover,
		bool launchPending, bool groundValid, float highestGroundGap, bool restingMotion)
	{
		if (flightActive || airborne || rollover || launchPending || !restingMotion) return true;
		return !groundValid || !std::isfinite(highestGroundGap)
			|| highestGroundGap > kParkGroundGap;
	}

	inline void Launch(State& state)
	{
		state.flightActive = true;
		state.airborneSeen = false;
		state.stallTime = 0;
		state.kick = true;
	}

	//a launch issued since the last airborne frame owns this touchdown
	inline bool LaunchPending(const State& state)
	{
		return state.flightActive && !state.airborneSeen;
	}

	inline void Land(State& state)
	{
		state.flightActive = false;
		state.airborneSeen = false;
		state.groundedTime = 0;
		state.wasGrounded = false;
		state.stallTime = 0;
	}

	inline bool ReleaseStalledFlight(State& state, bool grounded, bool still, float dt)
	{
		if (!state.flightActive || !grounded || !still) {
			state.stallTime = 0;
			return false;
		}
		if (std::isfinite(dt) && dt > 0) state.stallTime += dt > 0.05f ? 0.05f : dt;
		if (state.stallTime < kFlightStallTime) return false;
		Land(state);
		return true;
	}

	inline bool ObserveCarrierState(State& state, bool inAir, bool onGround)
	{
		if (!state.flightActive) return false;
		if (inAir) {
			state.airborneSeen = true;
			return false;
		}
		if (!onGround || !state.airborneSeen) return false;
		Land(state);
		return true;
	}

	//a touchdown inside the cooldown lands and waits for Advance, the cooldown paces every hop
	inline bool ReboundOnContact(State& state, bool inAir, bool onGround,
		bool landingCommitted, float cooldown)
	{
		if (onGround && !landingCommitted) return false;
		if (!ObserveCarrierState(state, inAir, onGround)) return false;
		if (!state.commanded || state.cooldown > 0) return false;
		if (!std::isfinite(cooldown) || cooldown < 0) cooldown = 0;
		Launch(state);
		state.cooldown = cooldown;
		state.launched = true;
		return true;
	}

	inline float RiseGrace(float speed, float gravityScale = 1.0f)
	{
		if (!std::isfinite(speed) || speed <= 0) return 0.18f;
		if (!std::isfinite(gravityScale) || gravityScale <= 0) gravityScale = 1.0f;
		return Clamp(speed / (9.81f * gravityScale) + 0.1f, 0.18f, 1.0f);
	}

	//the hull has left the ground once it rises this far above the lowest probe
	constexpr float kLiftGap = 6.0f;
	struct TouchState {
		int count = 0;
		int framesSinceContact = 1000;
		bool lifted = false;
	};

	//a touchdown is the first solver contact after the hull left the ground
	inline bool ObserveContact(TouchState& touch, int contactCount, float gap)
	{
		bool contact = contactCount != touch.count;
		touch.count = contactCount;
		if (contact) touch.framesSinceContact = 0;
		else if (touch.framesSinceContact < 1000) touch.framesSinceContact++;
		if (std::isfinite(gap) && gap > kLiftGap) touch.lifted = true;
		if (!contact || !touch.lifted) return false;
		touch.lifted = false;
		return true;
	}

	//a touchdown outside the cooldown pumps the next hop, inside it the body bounces on its own
	inline bool PumpOnTouchdown(State& state, float cooldown)
	{
		Land(state);
		state.touchdown = true;
		if (!state.commanded || state.cooldown > 0) return false;
		if (!std::isfinite(cooldown) || cooldown < 0) cooldown = 0;
		Launch(state);
		state.cooldown = cooldown;
		state.launched = true;
		return true;
	}

	inline float TouchdownVolume(float speed)
	{
		if (!std::isfinite(speed)) return 0.45f;
		return Clamp(0.45f + std::fabs(speed) / 8.0f * 0.45f, 0.45f, 0.9f);
	}

	inline PlanarMotion AdvancePlanar(State& state, float forward, float left,
		float throttle, float serviceBrake, float handbrake, float steer,
		float dt, float forwardMax, float reverseMax, float acceleration,
		float lateralAcceleration, float wheelbase,
		float yawRateMax = kMaximumYawRate, float yawAcceleration = kYawAcceleration,
		const Locomotion* hop = nullptr)
	{
		PlanarMotion out;
		if (!std::isfinite(yawRateMax) || yawRateMax <= 0) yawRateMax = kMaximumYawRate;
		if (!std::isfinite(yawAcceleration) || yawAcceleration <= 0) yawAcceleration = kYawAcceleration;
		if (!std::isfinite(forward) || !std::isfinite(left)
			|| !std::isfinite(throttle) || !std::isfinite(serviceBrake)
			|| !std::isfinite(handbrake) || !std::isfinite(steer)
			|| !std::isfinite(dt) || dt <= 0 || !std::isfinite(forwardMax)
			|| !std::isfinite(reverseMax) || !std::isfinite(acceleration)
			|| !std::isfinite(lateralAcceleration) || !std::isfinite(wheelbase)) {
			state.yawRate = 0;
			return out;
		}
		dt = Clamp(dt, 0, 0.05f);
		forwardMax = forwardMax > 0 ? forwardMax : 0;
		reverseMax = reverseMax > 0 ? reverseMax : 0;
		acceleration = acceleration > 0 ? acceleration : 0;
		lateralAcceleration = lateralAcceleration > 0 ? lateralAcceleration : 0;
		throttle = Clamp(throttle, -1.0f, 1.0f);
		float brake = Clamp(serviceBrake > handbrake ? serviceBrake : handbrake, 0, 1.0f);
		float target = throttle >= 0 ? throttle * forwardMax : throttle * reverseMax;
		float rate = acceleration;
		if (brake > 0.01f) {
			target = 0;
			rate *= 1.0f + brake * 2.0f;
		}
		else if (std::fabs(throttle) < 0.05f)
			rate *= 0.12f;
		if (hop) {
			float gain = Clamp(std::isfinite(hop->launchGain) ? hop->launchGain : kLaunchGain, 0, 1.0f);
			float friction = std::isfinite(hop->groundFriction) && hop->groundFriction >= 0
				? hop->groundFriction
				: kGroundFriction;
			float grip = Clamp(std::isfinite(hop->touchdownGrip) ? hop->touchdownGrip : kTouchdownGrip, 0, 1.0f);
			if (hop->kick) {
				out.forward = forward + (target - forward) * gain;
				out.left = left * (1.0f - gain);
				state.kickDeltaV = out.forward - forward;
			} else if (hop->contact || hop->touchdown) {
				float keep = hop->touchdown ? 1.0f - grip : 1.0f;
				float slow = friction * (1.0f + brake * 2.0f) * dt;
				out.forward = Approach(forward * keep, 0, slow);
				out.left = Approach(left * keep, 0, slow);
			} else {
				out.forward = forward;
				out.left = left;
			}
		} else {
			out.forward = Approach(forward, target, rate * dt);
			out.left = Approach(left, 0, lateralAcceleration * dt);
		}
		float steeringWheelbase = wheelbase > kMinimumSteeringWheelbase
			? wheelbase : kMinimumSteeringWheelbase;
		float lock = Clamp(steer * SteeringScale(wheelbase),
			-kMaximumSteeringAngle, kMaximumSteeringAngle);
		float rolling = -out.forward / steeringWheelbase * std::tan(lock);
		float pivot = -lock / kMaximumSteeringAngle * yawRateMax;
		float roll = Clamp(std::fabs(out.forward) / kPivotFadeSpeed, 0, 1.0f);
		float desiredYaw = Clamp(pivot + (rolling - pivot) * roll,
			-yawRateMax, yawRateMax);
		state.yawRate = Approach(state.yawRate, desiredYaw, yawAcceleration * dt);
		out.yawRate = state.yawRate;
		out.headingDelta = -state.yawRate * dt;
		return out;
	}

	inline bool StabilizeAngular(float upX, float upY, float upZ,
		float angularX, float angularY, float angularZ, AngularMotion& out)
	{
		if (!std::isfinite(upX) || !std::isfinite(upY) || !std::isfinite(upZ)
			|| !std::isfinite(angularX) || !std::isfinite(angularY)
			|| !std::isfinite(angularZ))
			return false;
		float lengthSq = upX * upX + upY * upY + upZ * upZ;
		if (!std::isfinite(lengthSq) || lengthSq < 0.25f) return false;
		float inverseLength = 1.0f / std::sqrt(lengthSq);
		out.x = upY * inverseLength * kRightingGain;
		out.y = -upX * inverseLength * kRightingGain;
		float correction = std::sqrt(out.x * out.x + out.y * out.y);
		if (correction > kRightingRate) {
			float scale = kRightingRate / correction;
			out.x *= scale;
			out.y *= scale;
		}
		out.z = angularZ;
		return true;
	}

	//steering alone turns on the spot, only throttle asks for a hop
	inline float CommandIntent(float throttle)
	{
		return std::isfinite(throttle) ? std::fabs(throttle) : 0;
	}

	inline bool Advance(State& state, bool enabled, bool grounded, float intent,
		float dt, float cooldown)
	{
		if (!enabled) {
			state = State();
			return false;
		}
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		if (!std::isfinite(intent)) intent = 0;
		if (!std::isfinite(cooldown) || cooldown < 0) cooldown = 0;
		state.cooldown -= dt;
		if (state.cooldown < 0) state.cooldown = 0;
		bool commanded = intent >= 0.08f;
		state.commanded = commanded;
		if (!grounded)
			state.groundedTime = 0;
		else if (!state.wasGrounded)
			state.groundedTime = 0;
		else
			state.groundedTime += dt > 0.05f ? 0.05f : dt;
		bool settled = state.groundedTime >= kGroundSettleTime;
		bool launch = grounded && commanded && !state.flightActive && state.cooldown <= 0
			&& (!state.launched || settled);
		state.wasGrounded = grounded;
		if (launch) {
			state.cooldown = cooldown;
			state.groundedTime = 0;
			state.launched = true;
		}
		return launch;
	}
}
