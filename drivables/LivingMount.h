#pragma once

#include <cmath>

namespace LivingMount
{
	constexpr unsigned kIdleGroup = 0;
	constexpr unsigned kForwardGroup = 3;
	constexpr unsigned kBackwardGroup = 4;
	constexpr unsigned kLeftGroup = 5;
	constexpr unsigned kRightGroup = 6;
	constexpr unsigned kFastForwardGroup = 7;
	constexpr unsigned kFastBackwardGroup = 8;
	constexpr unsigned kFastLeftGroup = 9;
	constexpr unsigned kFastRightGroup = 10;
	//sprint left/right live in the unused dodge movement groups, canter takes
	//dodge forward and the sideways jump loops the mount's move flags never select
	constexpr unsigned kDodgeForwardGroup = 11;
	constexpr unsigned kDodgeLeftGroup = 13;
	constexpr unsigned kDodgeRightGroup = 14;
	constexpr unsigned kJumpLoopLeftGroup = 238;
	constexpr unsigned kJumpLoopRightGroup = 239;
	constexpr unsigned kTurnLeftGroup = 15;
	constexpr unsigned kTurnRightGroup = 16;
	constexpr unsigned kJumpStartGroup = 227;
	constexpr unsigned kJumpLoopGroup = 228;
	constexpr unsigned kJumpLandGroup = 229;
	//the gallop rides the free movement-slot groups with matching rider clips
	constexpr unsigned kJumpLoopForwardGroup = 236;
	constexpr unsigned kJumpLoopBackwardGroup = 237;
	constexpr unsigned kDodgeBackGroup = 12;
	constexpr float kJumpBufferSeconds = 0.15f;
	constexpr float kJumpAnimationSeconds = 1.333333f;
	constexpr float kJumpTouchdownSeconds = 0.25f;
	constexpr float kJumpRequestTimeoutSeconds = 0.35f;
	constexpr float kJumpStateTimeoutSeconds = 2.5f;
	constexpr float kSprintHoofCycleSeconds = 0.533333f;
	constexpr float kGallopHoofCycleSeconds = 0.6f;
	constexpr float kCanterHoofCycleSeconds = 0.666667f;

	struct FastHoofState
	{
		float phase = 0;
		unsigned char emitted = 0;
		unsigned char gait = 0;
		bool active = false;
	};

	struct Params
	{
		float topSpeed;
		float reverseSpeed;
		float acceleration;
		float turnRateDegrees;
		float runAnimationSpeed;
		float runThreshold;
		float sprintAnimationSpeed;
		float sprintThreshold;
		float canterAnimationSpeed;
		float canterThreshold;
		float pivotRateDegrees;
		//the yaw rate slews toward the steer command, seconds to reach it and to let
		//it go, a gallop turns at this fraction of the walk rate
		float turnAttackSeconds;
		float turnReleaseSeconds;
		float gallopTurnScale;
		//a gallop between the canter and the sprint, zero disables it
		float gallopAnimationSpeed;
		float gallopThreshold;
		//shares of the turn rate where the curve clips switch in and let go
		float turnClipEnter;
		float turnClipExit;
	};

	struct Input
	{
		float forward;
		float reverse;
		float brake;
		float steer;
		bool sprint;
		bool coast;		//paired actions preserve momentum and gait
		float sweepYaw;		//degrees per second a turn clip dictates, zero leaves the steer in charge
		float cap;		//units per second the forward rein may ask for, zero leaves the sprint flag to pick
	};

	struct State
	{
		float speed;
		float heading;
		bool running;
		bool sprinting;
		bool cantering;
		float yawRate;		//degrees per second, signed, carried between frames
		int steerSide;		//-1 left, 1 right, 0 straight, with hysteresis on the clips
		bool galloping;
	};

	constexpr float kDefaultTurnClipEnter = 0.5f;
	constexpr float kDefaultTurnClipExit = 0.3f;
	//a turn clip never sweeps the heading faster than this, the clip slows to match
	constexpr float kSoloTurnRateLimit = 90.0f;
	constexpr float kDefaultTurnAttack = 0.8f;
	constexpr float kDefaultTurnRelease = 0.5f;
	constexpr float kDefaultGallopTurnScale = 0.55f;
	constexpr float kBrakeDecelerationScale = 2.5f;
	constexpr float kWalkStopYawLimit = 5.0f;

	struct Output
	{
		float worldX;
		float worldY;
		float animationFrequency;
		unsigned animationGroup;
		float pivot;
		float turnCapacity;
		float turnDeadZone;
	};

	struct JumpState
	{
		bool keyDown;
		bool active;
		bool sawAirborne;
		float elapsed;
		float buffered = 0;
	};

	struct JumpOutput
	{
		bool request;
		bool present;
		bool finished;
	};

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : value > high ? high : value;
	}

	//a turn clip sweeps the error left over the time left, never faster than its authored
	//rate and never back against its own turn
	inline float MatchSweep(float authoredRate, float errorDegrees, float secondsLeft, float dt)
	{
		if (!std::isfinite(authoredRate) || authoredRate == 0 || !std::isfinite(errorDegrees)) return authoredRate;
		float toward = authoredRate > 0 ? errorDegrees : -errorDegrees;
		if (toward <= 0) return 0;
		float time = std::isfinite(secondsLeft) && secondsLeft > dt ? secondsLeft : dt;
		if (!std::isfinite(time) || time <= 0) return authoredRate;
		float rate = std::fmin(toward / time, std::fmin(std::fabs(authoredRate), kSoloTurnRateLimit));
		return authoredRate > 0 ? rate : -rate;
	}

	inline bool RelaxedStop(const Input& input, float yawRate)
	{
		return input.forward <= 0.05f && input.reverse <= 0.05f && input.brake <= 0.05f
			&& std::fabs(input.steer) <= 0.05f && std::fabs(yawRate) <= kWalkStopYawLimit;
	}

	inline float Approach(float value, float target, float step)
	{
		if (value < target) return value + step < target ? value + step : target;
		return value - step > target ? value - step : target;
	}

	inline float WrapAngle(float angle)
	{
		constexpr float pi = 3.14159265358979323846f;
		constexpr float twoPi = pi * 2.0f;
		if (!std::isfinite(angle)) return 0;
		angle = std::fmod(angle, twoPi);
		if (angle > pi) angle -= twoPi;
		else if (angle < -pi) angle += twoPi;
		return angle;
	}

	inline bool IsSprintGroup(unsigned group)
	{
		return group == kFastBackwardGroup || group == kDodgeLeftGroup
			|| group == kDodgeRightGroup;
	}

	inline bool IsGallopGroup(unsigned group)
	{
		return group == kJumpLoopForwardGroup || group == kJumpLoopBackwardGroup
			|| group == kDodgeBackGroup;
	}

	inline bool IsCanterGroup(unsigned group)
	{
		return group == kDodgeForwardGroup || group == kJumpLoopLeftGroup
			|| group == kJumpLoopRightGroup;
	}

	inline unsigned StepFastHooves(FastHoofState& state, unsigned group,
		float frequency, bool enabled, float dt, float sourcePhaseOffset = 0)
	{
		unsigned char gait = IsGallopGroup(group) ? 1 : IsSprintGroup(group) ? 2
			: IsCanterGroup(group) ? 3 : 0;
		float cycle = gait == 1 ? kGallopHoofCycleSeconds
			: gait == 2 ? kSprintHoofCycleSeconds : kCanterHoofCycleSeconds;
		if (!enabled || !gait || !std::isfinite(frequency) || frequency <= 0
			|| !std::isfinite(dt) || dt <= 0 || !std::isfinite(state.phase)
			|| state.phase < 0 || state.phase >= cycle) {
			state = FastHoofState();
			return 0;
		}
		if (!state.active || state.gait != gait) {
			state = FastHoofState();
			state.active = true;
			state.gait = gait;
		}
		if (!std::isfinite(sourcePhaseOffset) || sourcePhaseOffset < 0 || sourcePhaseOffset >= cycle)
			sourcePhaseOffset = 0;
		const float sprint[4] = { 0.00001f, 0.066667f, 0.266667f, 0.366667f };
		const float gallop[4] = { 0.00001f, 0.133333f, 0.366667f, 0.500000f };
		const float canter[3] = { 0.166667f, 0.533333f, 0.600000f };
		const float* contacts = gait == 1 ? gallop : gait == 2 ? sprint : canter;
		unsigned count = gait == 3 ? 3 : 4;
		float advance = dt * frequency;
		if (!std::isfinite(advance) || advance <= 0) {
			state = FastHoofState();
			return 0;
		}
		if (advance > cycle) advance = cycle;
		unsigned hits = 0;
		while (advance > 0) {
			float remaining = cycle - state.phase;
			float step = advance < remaining ? advance : remaining;
			float end = state.phase + step;
			for (unsigned i = 0; i < count; i++) {
				unsigned char bit = (unsigned char)(1u << i);
				float contact = contacts[i] - sourcePhaseOffset;
				if (contact < 0) contact += cycle;
				if (contact == 0) contact = 0.00001f;
				if (!(state.emitted & bit) && contact > state.phase
					&& contact <= end) {
					state.emitted |= bit;
					hits++;
				}
			}
			advance -= step;
			if (step < remaining) {
				state.phase = end;
				break;
			}
			state.phase = 0;
			state.emitted = 0;
		}
		return hits;
	}

	inline bool IsAirGroup(unsigned group)
	{
		return group == kJumpStartGroup || group == kJumpLoopGroup || group == kJumpLandGroup;
	}

	inline bool MeaningfulAir(bool presentationAir, bool falling,
		bool jumpPresent, bool pairedJump)
	{
		return presentationAir && (falling || jumpPresent || pairedJump);
	}

	inline bool WantsFallLoop(bool presentationAir, bool falling, bool pairedJump)
	{
		return presentationAir && falling && !pairedJump;
	}

	inline JumpOutput StepJump(JumpState& state, bool keyHeld,
		bool onGround, bool inAir, float dt, bool bufferInput = false)
	{
		JumpOutput out = {};
		if (!std::isfinite(state.elapsed) || state.elapsed < 0) state.elapsed = 0;
		float frameTime = std::isfinite(dt) && dt > 0 ? dt : 0;
		bool pressed = keyHeld && !state.keyDown;
		if (!bufferInput || !std::isfinite(state.buffered)) state.buffered = 0;
		state.buffered = Clamp(state.buffered - frameTime, 0, kJumpBufferSeconds);
		if (bufferInput && pressed) state.buffered = kJumpBufferSeconds;
		if ((pressed || state.buffered > 0) && !state.active && onGround) {
			state.buffered = 0;
			state.active = true;
			state.sawAirborne = false;
			state.elapsed = 0;
			out.request = true;
		}
		state.keyDown = keyHeld;
		if (state.active) {
			state.elapsed += frameTime;
			if (inAir) state.sawAirborne = true;
			//touchdown ends the jump, the takeoff clip's length never holds it open
			if ((state.sawAirborne && onGround
					&& state.elapsed >= kJumpTouchdownSeconds)
				|| (!state.sawAirborne && onGround
					&& state.elapsed > kJumpRequestTimeoutSeconds)
				|| state.elapsed > kJumpStateTimeoutSeconds) {
				out.finished = true;
				state.active = false;
				state.sawAirborne = false;
				state.elapsed = 0;
			}
		}
		out.present = state.active;
		return out;
	}

	inline float FollowYaw(float viewYaw, float previousMountYaw, float mountYaw)
	{
		if (!std::isfinite(viewYaw)) viewYaw = 0;
		return WrapAngle(viewYaw + WrapAngle(mountYaw - previousMountYaw));
	}

	//red dead style intent: the keys point relative to the view and the horse comes
	//round to that heading at its own rate, so the view leads and the mass follows.
	//no movement key means no turn, whatever the view is doing
	inline float ViewSteer(float viewYaw, float heading, float forward, float keySteer,
		float coneDegrees)
	{
		if (!std::isfinite(viewYaw) || !std::isfinite(heading)) return 0;
		//the angle reads forward as on or off, a pad trigger sets the speed and never the turn
		float f = std::isfinite(forward) && forward >= 0.05f ? 1.0f : 0;
		float k = std::isfinite(keySteer) ? Clamp(keySteer, -1, 1) : 0;
		if (f < 0.05f && std::fabs(k) < 0.05f) return 0;
		float cone = std::isfinite(coneDegrees) && coneDegrees > 1.0f ? coneDegrees : 25.0f;
		float error = WrapAngle(viewYaw + std::atan2(k, f) - heading);
		return Clamp(error / (cone * 0.01745329251994329577f), -1, 1);
	}

	//softens the 45-degree diagonal-to-lateral intent jump when forward is released while lateral is held
	inline float StepViewForwardBlend(float& forwardBlend, float forward, float keySteer, float dt)
	{
		if (!std::isfinite(forwardBlend)) forwardBlend = 0;
		float f = std::isfinite(forward) && forward >= 0.05f ? 1.0f : 0;
		float k = std::isfinite(keySteer) ? Clamp(keySteer, -1, 1) : 0;
		if (f >= 0.05f) forwardBlend = 1.0f;
		else if (std::fabs(k) < 0.05f) forwardBlend = 0;
		else {
			float step = std::isfinite(dt) && dt > 0 ? dt * 4.0f : 1.0f;
			forwardBlend = Approach(forwardBlend, 0, step);
		}
		return forwardBlend;
	}

	inline float ViewSteer(float viewYaw, float heading, float forward, float keySteer,
		float coneDegrees, float& forwardBlend, float dt)
	{
		if (!std::isfinite(viewYaw) || !std::isfinite(heading)) return 0;
		float f = StepViewForwardBlend(forwardBlend, forward, keySteer, dt);
		float k = std::isfinite(keySteer) ? Clamp(keySteer, -1, 1) : 0;
		if (f < 0.05f && std::fabs(k) < 0.05f) return 0;
		float cone = std::isfinite(coneDegrees) && coneDegrees > 1.0f ? coneDegrees : 25.0f;
		float error = WrapAngle(viewYaw + std::atan2(k, f) - heading);
		return Clamp(error / (cone * 0.01745329251994329577f), -1, 1);
	}

	//the view drifts back behind the horse at this rate while the mouse rests, so a
	//hard turn leaves it trailing by yaw rate over rate and the horse turns in frame
	constexpr float kViewHoldSeconds = 0.6f;
	inline float RecentreYaw(float viewYaw, float heading, float rate, float dt)
	{
		if (!std::isfinite(viewYaw)) return std::isfinite(heading) ? heading : 0;
		if (!std::isfinite(heading)) return viewYaw;
		float k = std::isfinite(rate) && std::isfinite(dt) ? rate * dt : 0;
		k = Clamp(k, 0, 1);
		return WrapAngle(viewYaw + WrapAngle(heading - viewYaw) * k);
	}

	//forward alone makes the view the destination, it holds until the horse is this close
	constexpr float kViewAimDeadbandDegrees = 2.0f;
	inline bool ViewAims(float forward, float keySteer)
	{
		return std::isfinite(forward) && std::isfinite(keySteer) && forward >= 0.05f
			&& std::fabs(keySteer) < 0.05f;
	}

	inline float ViewRecentreRate(float viewYaw, float heading, bool aims, float hold, float rate)
	{
		if (hold > 0) return 0;
		if (aims && std::fabs(WrapAngle(viewYaw - heading)) > kViewAimDeadbandDegrees * 0.01745329251994329577f)
			return 0;
		return rate;
	}

	inline float VisualYaw(float heading, float offsetDegrees)
	{
		constexpr float degreesToRadians = 0.01745329251994329577f;
		if (!std::isfinite(offsetDegrees)) offsetDegrees = 0;
		return WrapAngle(heading + offsetDegrees * degreesToRadians);
	}

	inline Output Step(State& state, const Params& params, const Input& input,
		float animationSpeed, float dt)
	{
		if (!std::isfinite(state.speed)) state.speed = 0;
		state.heading = WrapAngle(state.heading);
		float frameTime = std::isfinite(dt) && dt > 0 ? dt : 0;
		float top = std::isfinite(params.topSpeed) && params.topSpeed > 0
			? params.topSpeed : 0;
		float reverse = std::isfinite(params.reverseSpeed) && params.reverseSpeed > 0
			? params.reverseSpeed : 0;
		float forwardInput = std::isfinite(input.forward) ? input.forward : 0;
		float reverseInput = std::isfinite(input.reverse) ? input.reverse : 0;
		float brakeInput = std::isfinite(input.brake) ? input.brake : 0;
		float steerInput = std::isfinite(input.steer) ? input.steer : 0;
		float runSpeed = std::isfinite(params.runAnimationSpeed)
			&& params.runAnimationSpeed > 0 ? params.runAnimationSpeed : 0;
		float runThreshold = std::isfinite(params.runThreshold)
			&& params.runThreshold > 0 ? params.runThreshold : 0;
		bool runEnabled = runSpeed > 0 && runThreshold > 0 && runThreshold < top;
		float normalTop = runEnabled && runSpeed < top ? runSpeed : top;
		float sprintSpeed = std::isfinite(params.sprintAnimationSpeed)
			&& params.sprintAnimationSpeed > 0 ? params.sprintAnimationSpeed : 0;
		float sprintThreshold = std::isfinite(params.sprintThreshold)
			&& params.sprintThreshold > 0 ? params.sprintThreshold : 0;
		bool sprintEnabled = runEnabled && sprintSpeed > 0
			&& sprintThreshold > runThreshold && sprintThreshold < top;
		float canterSpeed = std::isfinite(params.canterAnimationSpeed)
			&& params.canterAnimationSpeed > 0 ? params.canterAnimationSpeed : 0;
		float canterThreshold = std::isfinite(params.canterThreshold)
			&& params.canterThreshold > 0 ? params.canterThreshold : 0;
		bool canterEnabled = runEnabled && canterSpeed > 0
			&& canterThreshold > runThreshold
			&& canterThreshold < (sprintEnabled ? sprintThreshold : top);
		float gallopSpeed = std::isfinite(params.gallopAnimationSpeed)
			&& params.gallopAnimationSpeed > 0 ? params.gallopAnimationSpeed : 0;
		float gallopThreshold = std::isfinite(params.gallopThreshold)
			&& params.gallopThreshold > 0 ? params.gallopThreshold : 0;
		bool gallopEnabled = canterEnabled && gallopSpeed > 0
			&& gallopThreshold > canterThreshold
			&& gallopThreshold < (sprintEnabled ? sprintThreshold : top);
		if (!input.coast) {
			float forwardLimit = std::isfinite(input.cap) && input.cap > 0 ? Clamp(input.cap, 0, top)
				: input.sprint && sprintEnabled ? top : normalTop;
			float target = Clamp(forwardInput, 0, 1) * forwardLimit
				- Clamp(reverseInput, 0, 1) * reverse;
			float braking = Clamp(brakeInput, 0, 1);
			//opposite reins stop at zero before asking for the other direction
			if (state.speed > 0 && target < 0)
				braking = Clamp(reverseInput, braking, 1);
			else if (state.speed < 0 && target > 0)
				braking = Clamp(forwardInput, braking, 1);
			if (braking > 0) target = 0;
			float accel = std::isfinite(params.acceleration) && params.acceleration > 0
				? params.acceleration : 1.0f;
			float rateScale = 1.0f;
			if (braking > 0.05f) {
				bool hardStop = braking >= 0.9f && canterEnabled && state.speed > canterThreshold;
				float maxBrakeScale = hardStop ? 3.6f : kBrakeDecelerationScale;
				rateScale = 1.0f + (maxBrakeScale - 1.0f) * braking;
			} else if (target == 0 && runEnabled && std::fabs(state.speed) > runThreshold) {
				rateScale = 0.72f;
			}
			float step = accel * rateScale * frameTime;
			state.speed = Approach(state.speed, target, step);
		}
		bool turnInPlace = std::fabs(state.speed) <= 0.5f
			&& std::fabs(steerInput) > 0.05f;
		constexpr float degreesToRadians = 0.01745329251994329577f;
		if (!std::isfinite(state.yawRate)) state.yawRate = 0;
		float steerMeasure = Clamp(steerInput, -1, 1);
		float turnCapacity = 0;
		float attack = std::isfinite(params.turnAttackSeconds)
			&& params.turnAttackSeconds > 0 ? params.turnAttackSeconds : kDefaultTurnAttack;
		float release = std::isfinite(params.turnReleaseSeconds)
			&& params.turnReleaseSeconds > 0 ? params.turnReleaseSeconds : kDefaultTurnRelease;
		float pivotRate = std::isfinite(params.pivotRateDegrees)
			&& params.pivotRateDegrees > 0 ? params.pivotRateDegrees
			: std::isfinite(params.turnRateDegrees) ? params.turnRateDegrees : 0;
		if (turnInPlace) {
			//the pivot clip authors its own yaw rate. the heading builds to it over the
			//attack time and the clip plays at the share of that rate the horse has reached
			float targetRate = Clamp(steerInput, -1, 1) * pivotRate;
			bool building = std::fabs(targetRate) > std::fabs(state.yawRate)
				&& targetRate * state.yawRate >= 0;
			bool reversing = targetRate * state.yawRate < 0;
			float slewTime = building ? attack : reversing ? release * 0.5f
														   : release;
			float slew = pivotRate * frameTime / slewTime;
			state.yawRate = Approach(state.yawRate, targetRate, slew);
			state.heading = WrapAngle(state.heading
				+ state.yawRate * degreesToRadians * frameTime);
		}
		else {
			//one speed envelope for every gait, independent of the sprint key
			float turnRate = std::isfinite(params.turnRateDegrees)
				&& params.turnRateDegrees > 0 ? params.turnRateDegrees : 0;
			float gallopScale = std::isfinite(params.gallopTurnScale)
				&& params.gallopTurnScale > 0 ? Clamp(params.gallopTurnScale, 0.1f, 1.0f)
				: kDefaultGallopTurnScale;
			float turnScale = 1.0f;
			if (std::fabs(state.speed) > 0.5f) {
				float speedRange = state.speed >= 0 ? (sprintEnabled ? top : normalTop) : reverse;
				float pace = speedRange > 0 ? std::fabs(state.speed) / speedRange : 0;
				turnScale = 1.0f - (1.0f - gallopScale) * Clamp(pace, 0, 1);
			}
			float rateCap = turnRate * turnScale;
			turnCapacity = rateCap;
			float targetRate = std::fabs(state.speed) > 0.5f
				? Clamp(steerInput, -1, 1) * rateCap : 0;
			bool building = std::fabs(targetRate) > std::fabs(state.yawRate)
				&& targetRate * state.yawRate >= 0;
			bool reversing = targetRate * state.yawRate < 0;
			//the slew is a share of the gait's own cap; counter-steering reverses twice as fast
			float slewTime = building ? attack : reversing ? release * 0.5f
														   : release;
			float slew = rateCap * frameTime / slewTime;
			state.yawRate = Approach(state.yawRate, targetRate, slew);
			if (std::isfinite(input.sweepYaw) && input.sweepYaw != 0)
				state.yawRate = input.sweepYaw;
			steerMeasure = rateCap > 0 ? state.yawRate / rateCap : 0;
			state.heading = WrapAngle(state.heading
				+ state.yawRate * degreesToRadians * frameTime);
		}
		Output out = {};
		out.turnCapacity = turnCapacity;
		out.worldX = std::sin(state.heading) * state.speed;
		out.worldY = std::cos(state.heading) * state.speed;
		if (!input.coast) {
			if (!runEnabled || state.speed < runThreshold * 0.875f)
				state.running = false;
			else if (state.speed >= runThreshold)
				state.running = true;
			if (!sprintEnabled || state.speed < sprintThreshold * 0.875f)
				state.sprinting = false;
			else if (input.sprint && state.speed >= sprintThreshold)
				state.sprinting = true;
			if (!canterEnabled || state.speed < canterThreshold * 0.875f)
				state.cantering = false;
			else if (state.speed >= canterThreshold)
				state.cantering = true;
			if (!gallopEnabled || state.speed < gallopThreshold * 0.875f)
				state.galloping = false;
			else if (state.speed >= gallopThreshold)
				state.galloping = true;
		}
		//the curve clips follow the yaw the horse is actually making, so the bend
		//arrives as the turn builds and a reversal passes through the straight clip.
		//they switch on a firm turn and let go near straight, so small corrections
		//never flap walk and walk-left
		float clipEnter = std::isfinite(params.turnClipEnter) && params.turnClipEnter > 0
			? Clamp(params.turnClipEnter, 0.01f, 0.99f) : kDefaultTurnClipEnter;
		float clipExit = std::isfinite(params.turnClipExit) && params.turnClipExit > 0
			? Clamp(params.turnClipExit, 0.01f, clipEnter)
			: std::fmin(kDefaultTurnClipExit, clipEnter);
		out.turnDeadZone = clipExit;
		if (steerMeasure < -clipEnter) state.steerSide = -1;
		else if (steerMeasure > clipEnter) state.steerSide = 1;
		else if (std::fabs(steerMeasure) < clipExit) state.steerSide = 0;
		bool steerLeft = state.steerSide < 0;
		bool steerRight = state.steerSide > 0;
		if (state.speed > 0.5f) {
			if (state.sprinting)
				out.animationGroup = steerLeft ? kDodgeLeftGroup
					: steerRight ? kDodgeRightGroup : kFastBackwardGroup;
			else if (state.galloping)
				out.animationGroup = steerLeft ? kJumpLoopBackwardGroup
					: steerRight ? kDodgeBackGroup : kJumpLoopForwardGroup;
			else if (state.cantering)
				out.animationGroup = steerLeft ? kJumpLoopLeftGroup
					: steerRight ? kJumpLoopRightGroup : kDodgeForwardGroup;
			else if (state.running)
				out.animationGroup = steerLeft ? kFastLeftGroup
					: steerRight ? kFastRightGroup : kFastForwardGroup;
			else out.animationGroup = steerLeft ? kLeftGroup
				: steerRight ? kRightGroup : kForwardGroup;
		}
		else if (state.speed < -0.5f) out.animationGroup = kBackwardGroup;
		else out.animationGroup = kIdleGroup;
		//the stationary pivot is a paired special idle over the idle gait, the
		//movement turn groups stay idle copies for the unmounted mover
		//the pivot clip follows the yaw the horse is making, so it keeps playing while
		//a released turn fades
		if (std::fabs(state.speed) <= 0.5f && pivotRate > 0)
			out.pivot = Clamp(state.yawRate / pivotRate, -1, 1);
		if (out.animationGroup) {
			float gaitSpeed = out.animationGroup == kFastBackwardGroup
				|| out.animationGroup == kDodgeLeftGroup
				|| out.animationGroup == kDodgeRightGroup
				? sprintSpeed
				: IsGallopGroup(out.animationGroup) ? gallopSpeed
				: out.animationGroup == kDodgeForwardGroup
					|| out.animationGroup == kJumpLoopLeftGroup
					|| out.animationGroup == kJumpLoopRightGroup
				? canterSpeed
				: out.animationGroup == kFastForwardGroup
					|| out.animationGroup == kFastLeftGroup
					|| out.animationGroup == kFastRightGroup
					? runSpeed : animationSpeed;
			out.animationFrequency = std::isfinite(gaitSpeed) && gaitSpeed > 0
				? std::fabs(state.speed) / gaitSpeed : 1.0f;
			out.animationFrequency = Clamp(out.animationFrequency, 0.05f, 3.0f);
		}
		else out.animationFrequency = 1.0f;
		return out;
	}
}
