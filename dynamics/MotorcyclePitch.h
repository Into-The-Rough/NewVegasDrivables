#pragma once
#include "BoardingRock.h"
#include <cmath>

namespace MotorcyclePitch
{
	struct ForkPose
	{
		const void* wheel = nullptr;
		const void* parent = nullptr;
		float settled = 0;
		bool valid = false;
		bool touchdownArmed = false;
	};

	struct Input
	{
		float dt = 0;
		float throttle = 0;
		bool leanBack = false;
		bool backPressed = false;
		float rearForce = 0;
		float frontForce = 0;
		float mass = 0;
		float cgHeight = 0;
		float frontDistance = 0;
		float rearDistance = 0;
		float speed = 0;
		bool frontGrounded = false;
		bool rearGrounded = false;
		float wheelieCap = 0;
		float stoppieCap = 0;
		float riderPull = 0;
		float riderPush = 0;
		float yank = 0;
		float rearOmega = 0;
	};

	struct State
	{
		float angle = 0;
		float rate = 0;
		float leanBack = 0;
		float leanForward = 0;
		float tapRemaining = 0;
		float strength = 0;
		float balance = 0, balanceVelocity = 0, balanceSpeed = 0;
		float swing = 0, swingRate = 0;
		float rearOmega = 0;
		BoardingRock::Spring landing;
		bool backHeld = false;
		bool gestureArmed = false;
		bool raised = false;
		bool stoppie = false;
	};

	enum Event
	{
		kLift = 1, kLower = 2, kTouchdown = 4,
		kStoppieLift = 8, kStoppieLower = 16, kStoppieTouchdown = 32
	};

	constexpr float kGravity = 9.81f;
	//share of the static weight moment the rider's lean supplies, scaled by throttle or brake demand
	constexpr float kRiderPull = 0.80f;
	constexpr float kRiderPush = 0.72f;
	constexpr float kShiftRise = 0.25f, kShiftFall = 0.22f;
	constexpr float kDampingRatio = 0.25f;
	constexpr float kLandingGain = 0.35f, kLandingRateCap = 4.0f;
	constexpr float kLandingOmega = 22.0f;
	constexpr float kDoublePressWindow = 0.35f;
	constexpr float kStoppieStartSpeed = 6.0f, kStoppieEndSpeed = 2.5f;
	constexpr float kStoppieCap = 0.4363323f;
	constexpr float kLiftAngle = 0.01f;
	constexpr float kAmountAngle = 0.35f;
	constexpr float kForkContactAngle = 0.0174532925f, kForkExtension = 2.0f;
	constexpr float kBalanceSteer = 0.65f, kBalanceRoll = 0.104719755f;
	constexpr float kInstabilityGain = 5.5f;
	constexpr float kBalanceSpeedLow = 8, kBalanceSpeedHigh = 40;
	constexpr float kTouchdownClearance = .35f;
	constexpr float kSubstep = 1.0f / 120.0f;
	//the rider stops pushing past this share of the cap, the limit stiffens hard beyond it
	constexpr float kSoftCapStart = 0.85f, kSoftCap = 0.5f, kHardCap = 1.2f;
	constexpr float kSwingFrequency = 0.9f, kSwingDamping = 0.30f;
	constexpr float kSwingSteer = 0.14f, kSwingRate = 0.06f, kSwingLimit = 0.35f;
	constexpr float kSwingRoll = 0.45f;
	constexpr float kForkDive = 6.0f;
	constexpr float kRearSpinDown = 1.2f;

	inline float Smooth(float x)
	{
		x = BoardingRock::Clamp(x, 0, 1);
		return x * x * (3 - 2 * x);
	}

	inline float Angle(const State& state)
	{
		return state.angle + state.landing.position;
	}

	inline float WheelieAngle(const State& state)
	{
		float angle = Angle(state);
		return angle > 0 ? angle : 0;
	}

	inline float StoppieAngle(const State& state)
	{
		float angle = Angle(state);
		return angle < 0 ? -angle : 0;
	}

	inline float Amount(const State& state)
	{
		return Smooth(state.angle / kAmountAngle);
	}

	inline float StoppieAmount(const State& state)
	{
		return Smooth(-state.angle / kAmountAngle);
	}

	inline bool Busy(const State& state)
	{
		return state.angle != 0 || state.rate != 0 || state.leanBack > 0 || state.leanForward > 0
			|| state.gestureArmed || std::fabs(state.landing.position) > 0.0001f
			|| std::fabs(state.landing.velocity) > 0.001f;
	}

	inline float TailYaw(const State& state)
	{
		return state.swing * StoppieAmount(state);
	}

	inline float TailRoll(const State& state)
	{
		return state.swing * kSwingRoll * StoppieAmount(state);
	}

	inline float ForkDive(const State& state)
	{
		return kForkDive * StoppieAmount(state);
	}

	inline float RearSpin(const State& state, float liveOmega)
	{
		return state.angle < 0 ? state.rearOmega : liveOmega;
	}

	//the tail wags about the front contact while it is up, steering and pitch motion feed it,
	//the tyre kills it the moment the rear is back on the ground
	inline void UpdateSwing(State& state, float dt, float steering, float speed)
	{
		if (state.angle >= 0) { state.swing = state.swingRate = 0; return; }
		if (!std::isfinite(dt) || dt <= 0) return;
		if (!std::isfinite(steering)) steering = 0;
		steering = BoardingRock::Clamp(steering, -1, 1);
		float pace = std::isfinite(speed) ? BoardingRock::Clamp(std::fabs(speed) / 15.0f, 0.3f, 1.0f) : 0.3f;
		float rate = std::isfinite(state.rate) ? BoardingRock::Clamp(state.rate, -4, 4) : 0;
		float target = (steering * kSwingSteer + rate * kSwingRate) * pace;
		dt = BoardingRock::Clamp(dt, 0, .1f);
		int steps = static_cast<int>(std::ceil(dt * 120));
		float step = dt / steps;
		float omega = 6.283185307f * kSwingFrequency;
		for (int i = 0; i < steps; ++i) {
			state.swingRate += (omega * omega * (target - state.swing)
				- 2.0f * kSwingDamping * omega * state.swingRate) * step;
			state.swing += state.swingRate * step;
			if (state.swing > kSwingLimit || state.swing < -kSwingLimit) {
				state.swing = BoardingRock::Clamp(state.swing, -kSwingLimit, kSwingLimit);
				if (state.swing * state.swingRate > 0) state.swingRate = 0;
			}
		}
	}

	inline float BalanceAngle(float lever, float height)
	{
		return lever > 0 && height > 0 ? std::atan(lever / height) : 0;
	}

	inline float SteeringBias(const State& state)
	{
		return kInstabilityGain * state.balance * (.08f + (kBalanceSteer - .08f) * state.balanceSpeed) * Amount(state);
	}

	inline float BalanceRoll(const State& state)
	{
		return kInstabilityGain * state.balance * kBalanceRoll * (.25f + .75f * state.balanceSpeed) * Amount(state);
	}

	inline bool ContactTouchdown(ForkPose& fork, const State& state, bool measured, float clearance)
	{
		if (!fork.valid) { fork.touchdownArmed = false; return false; }
		if (WheelieAngle(state) > kForkContactAngle) {
			fork.touchdownArmed = true;
			return false;
		}
		if (!fork.touchdownArmed || !measured || !std::isfinite(clearance)
			|| std::fabs(clearance) > kTouchdownClearance) return false;
		fork.touchdownArmed = false;
		return true;
	}

	inline float Approach(float value, float target, float step)
	{
		if (value < target) return value + step < target ? value + step : target;
		return value - step > target ? value - step : target;
	}

	inline void UpdateBalance(State& state, float dt, float steering, bool supported, float speed)
	{
		if (!supported || state.angle <= 0) {
			state.balance = state.balanceVelocity = state.balanceSpeed = 0;
			return;
		}
		if (!std::isfinite(dt) || dt <= 0) return;
		if (!std::isfinite(steering)) steering = 0;
		steering = BoardingRock::Clamp(steering, -1, 1);
		float pace = std::isfinite(speed) ? BoardingRock::Clamp(
			(std::fabs(speed) - kBalanceSpeedLow) / (kBalanceSpeedHigh - kBalanceSpeedLow), 0, 1) : 0;
		pace = pace * pace * (3 - 2 * pace);
		dt = BoardingRock::Clamp(dt, 0, .1f);
		int steps = static_cast<int>(std::ceil(dt * 120));
		float step = dt / steps;
		//pitch motion knocks the sideways balance, a steady hold settles
		float excitation = BoardingRock::Clamp(state.rate * 0.9f, -1, 1) * (.35f + .65f * pace);
		for (int i = 0; i < steps; ++i) {
			state.balanceSpeed += (pace - state.balanceSpeed) * (1 - std::exp(-step * 5));
			state.balanceVelocity += ((excitation - state.balance) * 36
				- state.balanceVelocity * 5 + steering * 40) * step;
			state.balance += state.balanceVelocity * step;
			if (state.balance > 1 || state.balance < -1) {
				state.balance = BoardingRock::Clamp(state.balance, -1, 1);
				if (state.balance * state.balanceVelocity > 0) state.balanceVelocity = 0;
			}
		}
	}

	inline unsigned Step(State& state, const Input& in)
	{
		if (!std::isfinite(in.dt) || in.dt <= 0) return 0;
		float dt = BoardingRock::Clamp(in.dt, 0, 0.1f);
		bool speedOk = std::isfinite(in.speed);
		bool gestureLive = in.frontGrounded && speedOk && in.speed > kStoppieEndSpeed;
		state.tapRemaining = BoardingRock::Clamp(state.tapRemaining - in.dt, 0, kDoublePressWindow);
		bool pressed = in.backPressed && !state.backHeld;
		state.backHeld = in.backPressed;
		if (!gestureLive || !in.backPressed) state.gestureArmed = false;
		if (!gestureLive) state.tapRemaining = 0;
		else if (pressed && !state.gestureArmed && state.angle >= 0 && !state.raised
			&& in.speed >= kStoppieStartSpeed) {
			if (state.tapRemaining > 0) {
				state.gestureArmed = true;
				state.tapRemaining = 0;
				state.strength = BoardingRock::Clamp(0.45f + 0.55f * (in.speed - kStoppieStartSpeed) / 10.0f, 0.45f, 1.0f);
			}
			else state.tapRemaining = kDoublePressWindow;
		}
		bool wantBack = in.leanBack && in.rearGrounded && state.angle >= 0;
		bool yankNow = wantBack && state.leanBack == 0 && state.angle == 0 && in.frontGrounded;
		state.leanBack = Approach(state.leanBack, wantBack ? 1.0f : 0, dt / (wantBack ? kShiftRise : kShiftFall));
		state.leanForward = Approach(state.leanForward, state.gestureArmed ? 1.0f : 0,
			dt / (state.gestureArmed ? kShiftRise : kShiftFall));

		float m = in.mass, h = in.cgHeight, a = in.frontDistance, b = in.rearDistance;
		bool geometryOk = std::isfinite(m) && std::isfinite(h) && std::isfinite(a) && std::isfinite(b)
			&& m > 0 && h > 0 && a > 0 && b > 0;
		float wheelieCap = std::isfinite(in.wheelieCap) ? BoardingRock::Clamp(in.wheelieCap, 0, 1.2f) : 0;
		float stoppieCap = std::isfinite(in.stoppieCap) ? BoardingRock::Clamp(in.stoppieCap, 0, 1.0f) : 0;
		float rearForce = std::isfinite(in.rearForce) && in.rearForce > 0 ? in.rearForce : 0;
		float brakeForce = std::isfinite(in.frontForce) && in.frontForce < 0 ? -in.frontForce : 0;
		float throttle = std::isfinite(in.throttle) ? BoardingRock::Clamp(in.throttle, 0, 1) : 0;
		float riderPull = std::isfinite(in.riderPull) ? BoardingRock::Clamp(in.riderPull, 0, 0.98f) : kRiderPull;
		float riderPush = std::isfinite(in.riderPush) ? BoardingRock::Clamp(in.riderPush, 0, 0.98f) : kRiderPush;
		float yank = std::isfinite(in.yank) ? BoardingRock::Clamp(in.yank, 0, 4.0f) : 0;
		unsigned events = 0;
		bool wasRaised = state.raised, wasStoppie = state.stoppie;
		bool wasFrontUp = state.angle > 0, wasRearUp = state.angle < 0;
		if (!geometryOk || (!in.frontGrounded && !in.rearGrounded)) {
			state.angle = state.rate = 0;
		}
		else {
			//the tug on the bars as the rider throws their weight back, a rate the moment then has to keep
			if (yankNow && throttle > 0) state.rate += yank * throttle;
			int steps = static_cast<int>(std::ceil(dt / kSubstep));
			float step = dt / steps;
			for (int i = 0; i < steps; ++i) {
				float sn = std::sin(state.angle), cs = std::cos(state.angle);
				//about the rear contact, positive nose up
				float pull = riderPull * state.leanBack * throttle;
				float leverWeightRear = b * cs - h * sn;
				float leverForceRear = b * sn + h * cs;
				float momentUp = rearForce * leverForceRear - (1 - pull) * m * kGravity * leverWeightRear;
				//about the front contact, positive rear up
				float push = riderPush * state.leanForward;
				float leverWeightFront = a * cs + h * sn;
				float leverForceFront = -a * sn + h * cs;
				float momentRear = brakeForce * leverForceFront - (1 - push) * m * kGravity * leverWeightFront;
				float inertia = 0, moment = 0, stiffness = 0;
				if (state.angle > 0 || (state.angle == 0
					&& (state.rate > 0 || (momentUp > 0 && momentUp >= momentRear)))) {
					inertia = m * (b * b + h * h);
					moment = momentUp;
					stiffness = m * kGravity * b;
				}
				else if (state.angle < 0 || (state.angle == 0 && (state.rate < 0 || momentRear > 0))) {
					inertia = m * (a * a + h * h);
					moment = -momentRear;
					stiffness = m * kGravity * a;
				}
				if (inertia <= 0) {
					state.rate = 0;
					continue;
				}
				float damping = 2.0f * kDampingRatio * std::sqrt(stiffness * inertia);
				float cap = state.angle >= 0 ? wheelieCap : stoppieCap;
				float magnitude = std::fabs(state.angle), soft = cap * kSoftCapStart;
				if (cap > 0 && magnitude > soft) {
					float x = (magnitude - soft) / (cap - soft);
					float limit = kSoftCap * stiffness * (x + 3.0f * x * x);
					moment -= (state.angle > 0 ? 1.0f : -1.0f) * limit;
				}
				state.rate += (moment - damping * state.rate) / inertia * step;
				float next = state.angle + state.rate * step;
				if ((state.angle > 0 && next <= 0) || (state.angle < 0 && next >= 0)) {
					float impact = std::fabs(state.rate);
					if (impact > kLandingRateCap) impact = kLandingRateCap;
					state.landing.velocity += (state.angle > 0 ? -1.0f : 1.0f) * impact * kLandingGain;
					next = 0;
					state.rate = 0;
				}
				if (next > wheelieCap * kHardCap) { next = wheelieCap * kHardCap; if (state.rate > 0) state.rate = 0; }
				else if (next < -stoppieCap * kHardCap) { next = -stoppieCap * kHardCap; if (state.rate < 0) state.rate = 0; }
				state.angle = next;
			}
		}
		if (!std::isfinite(state.angle) || !std::isfinite(state.rate)) state.angle = state.rate = 0;
		if (state.angle < 0) state.rearOmega *= std::exp(-dt / kRearSpinDown);
		else state.rearOmega = std::isfinite(in.rearOmega) ? in.rearOmega : 0;
		state.raised = state.angle > kLiftAngle;
		state.stoppie = state.angle < -kLiftAngle;
		if (state.raised != wasRaised) events |= state.raised ? kLift : kLower;
		if (state.stoppie != wasStoppie) events |= state.stoppie ? kStoppieLift : kStoppieLower;
		if (wasFrontUp && state.angle == 0) events |= kTouchdown;
		if (wasRearUp && state.angle == 0) events |= kStoppieTouchdown;
		BoardingRock::Step(state.landing, dt, kLandingOmega);
		if (std::fabs(state.landing.position) < 0.00001f && std::fabs(state.landing.velocity) < 0.0001f)
			state.landing = {};
		return events;
	}
}
