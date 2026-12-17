#pragma once

#include "LivingMount.h"
#include <cmath>

namespace HorseSlope
{
	constexpr float kProbeHalfSpan = 50.0f;
	constexpr float kProbeInterval = 0.1f;
	constexpr float kMaxPitch = 0.95993109f;
	constexpr float kMaxGroundDrop = 96.0f;
	constexpr float kMaxGroundRise = 16.0f;
	constexpr float kResponse = 5.0f;
	constexpr float kMaxRoll = 0.08726646f;
	constexpr float kRollFollow = 0.35f;
	constexpr float kReleaseResponse = 9.0f;
	constexpr float kNearGroundInterval = 0.05f;
	constexpr float kNearGroundSeconds = 0.45f;
	constexpr float kGroundMemory = 0.15f;
	constexpr float kNearGroundExtraGap = 16.0f;
	constexpr float kNearGroundMaxGap = 40.0f;
	constexpr float kMinTravelSpeed = 1.0f;

	struct Contact
	{
		bool hit = false;
		float height = 0;
		float forwardNormal = 0;
		float upNormal = 0;
	};

	struct State
	{
		float pitch = 0;
		float target = 0;
		float height = 0;
		float targetHeight = 0;
		float probeWait = 0;
	};

	enum Reason {
		kSupported, kMissing, kInvalid, kRemote, kSteep, kDiscontinuous, kReleased,
		kUnavailable, kDisabled, kMounting, kAction, kSolo, kController,
		kAirborne, kSwimming, kJumping, kGait, kNearGround
	};

	struct Solution
	{
		float pitch = 0;
		float height = 0;
		Reason reason = kSupported;
	};

	struct Grounding
	{
		Solution sample{ 0, 0, kMissing };
		Solution nearSample;
		Contact points[3];
		float x = 0, y = 0, scale = 1;
		float gradientX = 0, gradientY = 0;
		float age = 1, groundedAge = 1, clearance = 0, airSeconds = 0;
		float largestGap = 0;
		unsigned nearFrames = 0;
		Reason rejected = kSupported;
		bool known = false, lastAir = false, blocked = true, assisted = false;
	};

	struct Travel {
		unsigned world = 0;
		float x = 0, y = 0, z = 0;

		bool Nearby(const Travel& next) const
		{
			if (!world || next.world != world) return false;
			float dx = next.x - x, dy = next.y - y, dz = next.z - z;
			return dx * dx + dy * dy + dz * dz <= kProbeHalfSpan * kProbeHalfSpan;
		}
	};

	inline void CrossCell(State& state, Grounding& ground)
	{
		//carry the pose and time off the ground, but require fresh terrain on either contact path
		state.probeWait = state.target = state.targetHeight = 0;
		ground.assisted = false;
		ground.sample = {0, 0, kMissing};
		ground.age = kNearGroundInterval;
	}

	inline const char* ReasonName(unsigned reason)
	{
		switch (reason) {
		case kSupported: return "supported";
		case kMissing: return "missing contact";
		case kInvalid: return "invalid contact";
		case kRemote: return "support out of reach";
		case kSteep: return "steep surface";
		case kDiscontinuous: return "step or ledge";
		case kUnavailable: return "scene unavailable";
		case kDisabled: return "disabled";
		case kMounting: return "mount or dismount";
		case kAction: return "paired action or hit";
		case kSolo: return "horse special action";
		case kController: return "no controller";
		case kAirborne: return "not grounded";
		case kSwimming: return "swimming";
		case kJumping: return "jump";
		case kGait: return "unsupported gait";
		case kNearGround: return "near ground";
		default: return "released";
		}
	}

	inline bool Locomotion(unsigned group)
	{
		using namespace LivingMount;
		switch (group) {
		case kIdleGroup:
		case kForwardGroup:
		case kBackwardGroup:
		case kLeftGroup:
		case kRightGroup:
		case kFastForwardGroup:
		case kFastLeftGroup:
		case kFastRightGroup:
		case kDodgeForwardGroup:
		case kJumpLoopLeftGroup:
		case kJumpLoopRightGroup:
		case kJumpLoopForwardGroup:
		case kJumpLoopBackwardGroup:
		case kDodgeBackGroup:
		case kFastBackwardGroup:
		case kDodgeLeftGroup:
		case kDodgeRightGroup:
		case kJumpLandGroup:
			return true;
		default:
			return false;
		}
	}

	inline Solution Solve(const Contact& front, const Contact& centre, const Contact& rear,
		float originZ, float scale)
	{
		if (!front.hit || !centre.hit || !rear.hit) return { 0, 0, kMissing };
		if (!std::isfinite(originZ) || !std::isfinite(scale)
			|| scale < 0.1f || scale > 10.0f) return { 0, 0, kInvalid };
		const Contact* points[] = { &front, &centre, &rear };
		for (const Contact* point : points) {
			if (!std::isfinite(point->height) || !std::isfinite(point->forwardNormal)
				|| !std::isfinite(point->upNormal)) return { 0, 0, kInvalid };
			if (point->upNormal < 0.5f) return { 0, 0, kSteep };
			if (std::fabs(point->height - originZ) > 180.0f * scale)
				return { 0, 0, kRemote };
		}
		float height = centre.height - originZ;
		if (height < -kMaxGroundDrop * scale || height > kMaxGroundRise * scale)
			return { 0, 0, kRemote };
		//the centre must belong to the same surface, not bridge a ledge or a gap.
		if (std::fabs((front.height + rear.height) * 0.5f - centre.height) > 12.0f * scale)
			return { 0, 0, kDiscontinuous };
		float pitch = std::atan2(front.height - rear.height, 2.0f * kProbeHalfSpan * scale);
		if (std::fabs(pitch) > kMaxPitch) return { 0, 0, kSteep };
		//two horizontal steps must not be mistaken for a continuous steep hill.
		float normalGrade = (std::atan2(-front.forwardNormal, front.upNormal)
			+ std::atan2(-centre.forwardNormal, centre.upNormal)
			+ std::atan2(-rear.forwardNormal, rear.upNormal)) / 3.0f;
		if (std::fabs(pitch - normalGrade) > 0.17453293f) return { 0, 0, kDiscontinuous };
		if (std::fabs(pitch) < 0.00872665f) pitch = 0;
		return { pitch, height, kSupported };
	}

	constexpr float kTurnBankLimit = 0.20943951f;
	constexpr float kCombinedRollLimit = 0.26179939f;

	inline float TurnBank(float speed, float yawRate)
	{
		if (!std::isfinite(speed) || !std::isfinite(yawRate) || speed <= 0) return 0;
		//positive yaw turns right, positive terrain roll raises the right hoof
		float acceleration = speed * (yawRate * 0.0174532925f);
		return LivingMount::Clamp(-std::atan(acceleration / 1500.0f), -kTurnBankLimit, kTurnBankLimit);
	}

	inline float SideRoll(float grade, float pitch)
	{
		if (!std::isfinite(grade) || !std::isfinite(pitch)) return 0;
		return LivingMount::Clamp(std::atan(grade * std::cos(pitch)) * kRollFollow, -kMaxRoll, kMaxRoll);
	}

	inline float FrameTime(float dt)
	{
		return std::isfinite(dt) ? LivingMount::Clamp(dt, 0, 0.1f) : 0;
	}

	inline void AdvanceGrounding(Grounding& ground, bool grounded, bool airborne,
		bool allowed, float dt)
	{
		if (!allowed || !std::isfinite(dt) || dt < 0) {
			ground = Grounding();
			return;
		}
		ground.age += dt;
		ground.groundedAge += dt;
		ground.assisted = false;
		if (grounded && !airborne) {
			ground.lastAir = ground.blocked = false;
			ground.airSeconds = 0;
		}
		else if (airborne && !grounded) {
			if (!ground.lastAir) {
				ground.blocked = !ground.known || ground.groundedAge > kGroundMemory;
				ground.airSeconds = 0;
				ground.largestGap = 0;
				ground.nearFrames = 0;
				ground.rejected = ground.blocked ? kMissing : kSupported;
			}
			ground.lastAir = true;
			ground.airSeconds += dt;
			if (ground.airSeconds > kNearGroundSeconds && !ground.blocked) {
				ground.blocked = true;
				ground.rejected = kAirborne;
			}
		}
		else ground = Grounding();
	}

	inline Solution GroundAt(const Grounding& ground, float x, float y, float z,
		float heading, float scale)
	{
		if (ground.sample.reason != kSupported) return ground.sample;
		if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)
			|| !std::isfinite(heading) || !std::isfinite(scale)
			|| std::fabs(scale - ground.scale) > 0.001f) return { 0, 0, kInvalid };
		float dx = x - ground.x, dy = y - ground.y;
		float reach = kProbeHalfSpan * scale;
		if (ground.age > kProbeInterval + 0.00001f || dx * dx + dy * dy > reach * reach)
			return { 0, 0, kRemote };
		//the cached centre plane follows reference motion between bounded native casts.
		float height = ground.points[1].height + dx * ground.gradientX + dy * ground.gradientY - z;
		float pitch = std::atan(ground.gradientX * std::sin(heading) + ground.gradientY * std::cos(heading));
		if (!std::isfinite(height) || !std::isfinite(pitch)) return { 0, 0, kInvalid };
		if (std::fabs(pitch) > kMaxPitch) return { 0, 0, kSteep };
		return { pitch, height, kSupported };
	}

	inline void RememberGround(Grounding& ground, const Solution& support, float scale)
	{
		float clearance = -support.height / scale;
		ground.known = support.reason == kSupported && std::isfinite(clearance)
			&& clearance >= 0 && clearance <= kNearGroundMaxGap;
		if (ground.known) {
			ground.clearance = clearance;
			ground.groundedAge = 0;
		}
	}

	inline bool NearGroundAllowed(const Grounding& ground, const Solution& support,
		float scale, float speed)
	{
		float clearance = -support.height / scale;
		return ground.lastAir && !ground.blocked && support.reason == kSupported
			&& std::isfinite(speed) && std::fabs(speed) > kMinTravelSpeed
			&& std::isfinite(clearance) && clearance >= 0
			&& clearance <= kNearGroundMaxGap
			&& clearance <= ground.clearance + kNearGroundExtraGap;
	}

	inline bool ConfirmNearGround(Grounding& ground, const Solution& support,
		float scale, float speed)
	{
		ground.assisted = NearGroundAllowed(ground, support, scale, speed);
		float clearance = -support.height / scale;
		if (support.reason == kSupported && std::isfinite(clearance) && clearance > ground.largestGap)
			ground.largestGap = clearance;
		if (ground.assisted) {
			ground.nearSample = support;
			++ground.nearFrames;
		}
		//once a drop is established, proximity during the fall cannot turn it back into a gait.
		else {
			ground.blocked = true;
			ground.rejected = support.reason != kSupported ? support.reason
				: std::fabs(speed) <= kMinTravelSpeed      ? kGait
														   : kRemote;
		}
		return ground.assisted;
	}

	inline bool ProbeDue(State& state, bool eligible, float dt)
	{
		if (!eligible) {
			state.target = 0;
			state.targetHeight = 0;
			state.probeWait = 0;
			return false;
		}
		state.probeWait -= FrameTime(dt);
		if (state.probeWait > 0.00001f) return false;
		state.probeWait = kProbeInterval;
		return true;
	}

	inline void Step(State& state, bool eligible, float dt)
	{
		if (!eligible) state.target = state.targetHeight = 0;
		float alpha = 1.0f - std::exp(-(eligible ? kResponse : kReleaseResponse) * FrameTime(dt));
		state.pitch += (state.target - state.pitch) * alpha;
		state.height += (state.targetHeight - state.height) * alpha;
		if (state.target == 0 && std::fabs(state.pitch) < 0.0001f) state.pitch = 0;
		if (state.targetHeight == 0 && std::fabs(state.height) < 0.001f) state.height = 0;
	}
}
