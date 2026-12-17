#pragma once

#include <cmath>
#include <cstdint>

namespace HorseLeadPolicy {
	constexpr float kStartMaxDistance = 260.0f;
	constexpr float kPullStartDistance = 108.0f;
	constexpr float kPullFullDistance = 152.0f;
	constexpr float kTrotStartDistance = 175.0f;
	constexpr float kBackUpDistance = 70.0f;
	constexpr float kBreakDistance = 310.0f;
	constexpr float kStuckDistance = 155.0f;
	constexpr float kStuckSeconds = 2.5f;
	constexpr float kStuckMinProgressSpeed = 6.0f;
	constexpr float kWalkSpeed = 128.0f;
	constexpr float kCatchupSpeed = 195.0f;
	constexpr float kBackUpSpeed = 52.0f;
	constexpr float kAccel = 260.0f;
	constexpr float kDecel = 340.0f;
	constexpr float kMaxTurnRateDeg = 105.0f;
	constexpr float kPivotTurnThresholdRad = 0.85f;
	constexpr float kPivotStopThresholdRad = 0.28f;
	constexpr float kMinRopeSag = 2.0f;
	constexpr float kMaxRopeSag = 9.5f;
	constexpr float kRopeTautLength = 120.0f;
	constexpr float kRopeSlackLength = 38.0f;
	constexpr float kPlayerWalkCapUnits = 138.0f;
	constexpr float kPi = 3.14159265358979323846f;

	enum class BreakReason : std::uint8_t {
		None = 0,
		Stretched,
		Blocked,
	};

	enum class Gait : std::uint8_t {
		Idle = 0,
		Walk,
		Trot,
		Back,
		TurnLeft,
		TurnRight,
	};

	struct State {
		float speed = 0;
		float heading = 0;
		float stuckSeconds = 0;
		float lastDistance = -1;
		int handSide = 1; //-1 left hand, +1 right hand
		bool pivoting = false;
	};

	struct Input {
		float horseX = 0, horseY = 0;
		float playerX = 0, playerY = 0;
		float playerYaw = 0;
		float playerSpeed = 0;
		float walkAnimSpeed = 128.0f;
		float trotAnimSpeed = 240.0f;
	};

	struct Output {
		float heading = 0;
		float speed = 0;
		float worldX = 0;
		float worldY = 0;
		float animFrequency = 1.0f;
		Gait gait = Gait::Idle;
		BreakReason broken = BreakReason::None;
	};

	struct ReleaseGate {
		std::uint32_t suppressed = 0;
		bool sampled = false;

		std::uint32_t Update(std::uint32_t down)
		{
			if (!sampled) {
				sampled = true;
				suppressed = down;
				return 0;
			}
			suppressed &= down;
			return down & ~suppressed;
		}

		void Reset()
		{
			suppressed = 0;
			sampled = false;
		}
	};

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : value > high ? high
												: value;
	}

	inline float WrapAngle(float angle)
	{
		if (!std::isfinite(angle)) return 0;
		constexpr float twoPi = kPi * 2.0f;
		angle = std::fmod(angle, twoPi);
		if (angle > kPi) angle -= twoPi;
		else if (angle < -kPi) angle += twoPi;
		return angle;
	}

	inline float Approach(float value, float target, float step)
	{
		if (value < target) return value + step < target ? value + step : target;
		return value - step > target ? value - step : target;
	}

	inline int ChooseHandSide(int current, float horseX, float horseY,
		float playerX, float playerY, float playerYaw)
	{
		float dx = horseX - playerX;
		float dy = horseY - playerY;
		if (!std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(playerYaw))
			return current < 0 ? -1 : 1;
		//right vector of yaw (clockwise from +Y) is (cos, -sin)
		float right = dx * std::cos(playerYaw) - dy * std::sin(playerYaw);
		if (current == 0) return right < -8.0f ? -1 : 1;
		if (current > 0 && right < -28.0f) return -1;
		if (current < 0 && right > 28.0f) return 1;
		return current;
	}

	inline float RopeSag(float ropeDistance)
	{
		if (!std::isfinite(ropeDistance) || ropeDistance <= 0) return kMaxRopeSag;
		float t = Clamp((ropeDistance - kRopeSlackLength) / (kRopeTautLength - kRopeSlackLength), 0.0f, 1.0f);
		return kMaxRopeSag - t * (kMaxRopeSag - kMinRopeSag);
	}

	inline void ClampGamepadWalkStick(std::int16_t& lx, std::int16_t& ly, float maxMagnitude = 16000.0f)
	{
		float x = static_cast<float>(lx);
		float y = static_cast<float>(ly);
		float length = std::sqrt(x * x + y * y);
		if (length <= maxMagnitude || length <= 0.001f) return;
		float scale = maxMagnitude / length;
		lx = static_cast<std::int16_t>(std::lround(x * scale));
		ly = static_cast<std::int16_t>(std::lround(y * scale));
	}

	inline Output Step(State& state, const Input& in, float dt)
	{
		Output out;
		out.heading = std::isfinite(state.heading) ? state.heading : 0;
		if (!std::isfinite(dt) || dt <= 0) return out;
		if (dt > 0.1f) dt = 0.1f;
		if (!std::isfinite(in.horseX) || !std::isfinite(in.horseY)
			|| !std::isfinite(in.playerX) || !std::isfinite(in.playerY))
			return out;

		float dx = in.playerX - in.horseX;
		float dy = in.playerY - in.horseY;
		float dist = std::sqrt(dx * dx + dy * dy);

		if (dist > kBreakDistance) {
			out.broken = BreakReason::Stretched;
			state.speed = 0;
			return out;
		}

		//track obstacle stall when rope is stretched but horse cannot close distance
		if (dist > kStuckDistance && state.lastDistance >= 0) {
			float progress = (state.lastDistance - dist) / dt;
			if (progress < kStuckMinProgressSpeed) state.stuckSeconds += dt;
			else state.stuckSeconds = Approach(state.stuckSeconds, 0, dt * 2.0f);
			if (state.stuckSeconds >= kStuckSeconds) {
				out.broken = BreakReason::Blocked;
				state.speed = 0;
				return out;
			}
		} else {
			state.stuckSeconds = 0;
		}
		state.lastDistance = dist;

		state.handSide = ChooseHandSide(state.handSide, in.horseX, in.horseY,
			in.playerX, in.playerY, in.playerYaw);

		//aim slightly behind the player's lead hand when pulling so the horse walks naturally at shoulder/rear flank
		float targetX = in.playerX;
		float targetY = in.playerY;
		if (dist > kPullStartDistance && std::isfinite(in.playerYaw) && in.playerSpeed > 15.0f) {
			float rx = std::cos(in.playerYaw) * static_cast<float>(state.handSide);
			float ry = -std::sin(in.playerYaw) * static_cast<float>(state.handSide);
			targetX += rx * 20.0f;
			targetY += ry * 20.0f;
		}
		float tdx = targetX - in.horseX;
		float tdy = targetY - in.horseY;
		float desiredHeading = (tdx * tdx + tdy * tdy) > 1.0f
			? std::atan2(tdx, tdy)
			: out.heading;
		float angleError = WrapAngle(desiredHeading - out.heading);
		float absError = std::fabs(angleError);

		float desiredSpeed = 0;
		bool backing = false;
		if (dist > kPullStartDistance) {
			state.pivoting = false;
			if (dist >= kTrotStartDistance) {
				float trotBlend = Clamp((dist - kTrotStartDistance) / 65.0f, 0.0f, 1.0f);
				desiredSpeed = kWalkSpeed + trotBlend * (kCatchupSpeed - kWalkSpeed);
			} else {
				float walkBlend = Clamp((dist - kPullStartDistance) / (kPullFullDistance - kPullStartDistance), 0.0f, 1.0f);
				desiredSpeed = walkBlend * kWalkSpeed;
			}
			//slow forward progress while making a sharp turn so the horse arcs cleanly
			float turnSlow = Clamp(1.0f - (absError - 0.5f) * 0.55f, 0.35f, 1.0f);
			desiredSpeed *= turnSlow;
		} else if (dist < kBackUpDistance && absError < 1.15f) {
			state.pivoting = false;
			backing = true;
			float backBlend = Clamp((kBackUpDistance - dist) / 28.0f, 0.35f, 1.0f);
			desiredSpeed = -kBackUpSpeed * backBlend;
		} else {
			desiredSpeed = 0;
			if (std::fabs(state.speed) < 8.0f) {
				if (!state.pivoting && absError > kPivotTurnThresholdRad) state.pivoting = true;
				else if (state.pivoting && absError < kPivotStopThresholdRad) state.pivoting = false;
			} else {
				state.pivoting = false;
			}
		}

		float turnRateRad = kMaxTurnRateDeg * (kPi / 180.0f);
		bool shouldTurn = desiredSpeed != 0 || state.pivoting;
		if (shouldTurn) {
			float maxStep = turnRateRad * dt;
			state.heading = WrapAngle(out.heading + Clamp(angleError, -maxStep, maxStep));
		}
		out.heading = state.heading;

		float rate = std::fabs(desiredSpeed) > std::fabs(state.speed) ? kAccel : kDecel;
		state.speed = Approach(state.speed, desiredSpeed, rate * dt);
		if (std::fabs(state.speed) < 1.5f && desiredSpeed == 0) state.speed = 0;

		out.speed = state.speed;
		out.worldX = std::sin(out.heading) * state.speed;
		out.worldY = std::cos(out.heading) * state.speed;

		float walkRef = in.walkAnimSpeed > 20.0f ? in.walkAnimSpeed : kWalkSpeed;
		float trotRef = in.trotAnimSpeed > walkRef ? in.trotAnimSpeed : 240.0f;

		if (state.speed > 12.0f) {
			if (state.speed > kWalkSpeed + 30.0f) {
				out.gait = Gait::Trot;
				out.animFrequency = Clamp(state.speed / trotRef, 0.72f, 1.25f);
			} else {
				out.gait = Gait::Walk;
				out.animFrequency = Clamp(state.speed / walkRef, 0.55f, 1.28f);
			}
		} else if (state.speed < -6.0f || backing) {
			out.gait = Gait::Back;
			out.animFrequency = Clamp(std::fabs(state.speed) / (walkRef * 0.55f), 0.65f, 1.15f);
		} else if (state.pivoting && absError >= kPivotStopThresholdRad) {
			out.gait = angleError < 0 ? Gait::TurnLeft : Gait::TurnRight;
			out.animFrequency = 1.0f;
		} else {
			out.gait = Gait::Idle;
			out.animFrequency = 1.0f;
		}

		return out;
	}
}
