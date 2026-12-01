#pragma once

#include <cmath>
#include <cstdint>
#include "LivingMount.h"
#include "dynamics/HavokBody.h"

namespace HorseFall
{
	constexpr float kStumbleSpeed = 8.0f;
	constexpr float kCrashSpeed = 11.0f;
	constexpr float kStumbleSeconds = 1.75f;
	constexpr float kHeavySeconds = 0.8f;
	constexpr float kHeavySpeed = 5.5f;
	constexpr float kFallPoseBelowTakeoff = 3.0f;
	constexpr float kFallPoseSpeed = 5.0f;
	constexpr float kFallPoseSeconds = 0.6f;
	constexpr float kFallPoseDescentSeconds = 1.0f;
	constexpr float kLandingLookahead = 0.25f;
	constexpr float kLandingProbeInterval = 0.05f;
	//a conservative presentation margin for feet below the reference and gravity
	//during the short linear lookahead; it never changes contact or impact physics.
	constexpr float kLandingMargin = 0.6f;
	constexpr unsigned kLandingProbes = 3;
	constexpr float kDamageStartSpeed = 6.5f;
	enum Severity { kClean, kStumble, kCrash };
	enum ControllerState { kOnGround, kJumping, kInAir };
	enum SupportState { kUnsupported, kSliding, kSupported };
	struct Vector { float x = 0, y = 0, z = 0; };
	inline Vector Sub(Vector a, Vector b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
	inline float Dot(Vector a, Vector b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
	inline float Length(Vector v) { return std::sqrt(Dot(v, v)); }
	inline bool Finite(Vector v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}
	struct Flight
	{
		float takeoffZ = 0, apexZ = 0, drop = 0, seconds = 0;
		bool active = false, falling = false;
		float descentSeconds = 0;
	};
	struct Sample
	{
		std::uintptr_t controller = 0, proxy = 0, cell = 0;
		unsigned ref = 0, epoch = 0, state = 0, support = 0;
		Vector velocity, position, normal, surfaceVelocity;
		float gravity = 0, velocityUnits = 0;
		float nativeDrop = 0;
		Flight flight;
		bool valid = false, continuous = false, supported = false, landed = false;
	};
	inline bool Air(const Sample& s) { return s.state == kJumping || s.state == kInAir; }
	inline bool SameStep(const Sample& a, const Sample& b, float dt)
	{
		if (!a.valid || !b.valid || a.ref != b.ref || a.epoch != b.epoch
			|| a.controller != b.controller || a.proxy != b.proxy || a.cell != b.cell
			|| a.velocityUnits != b.velocityUnits
			|| !std::isfinite(dt) || dt <= 0 || dt > 0.1f) return false;
		//positions and velocities are metres and metres/second, including the native scale.
		return Length(Sub(a.position, b.position)) <= 0.5f
			+ (Length(a.velocity) + Length(b.velocity) + 10.0f) * dt;
	}
	inline float RestoredDescent(const Sample& a, const Sample& b, float dt, bool jump)
	{
		if (!a.continuous || !SameStep(a, b, dt) || jump || a.state != kOnGround
			|| b.state != kInAir || b.gravity <= 0 || a.velocity.z >= -0.5f || b.velocity.z > 0
			|| b.velocity.z <= a.velocity.z * 0.25f) return b.velocity.z;
		//native ground-to-air can erase z before the first gravity step. retain that
		//step's downward change as well as the measured descent it erased.
		return a.velocity.z + b.velocity.z;
	}
	inline Flight TrackFlight(const Sample& a, const Sample& b, float dt)
	{
		Flight out;
		if (!a.continuous || !SameStep(a, b, dt)) return out;
		bool landing = a.state == kInAir && b.state == kOnGround && b.supported && b.landed;
		if (!landing && (b.state != kInAir || b.supported)) return out;
		//the native height is resettable and has a zero-height sentinel. keep this
		//ride's continuous observed apex separately so it can cross-check that value.
		if (a.state == kInAir && a.flight.active) out = a.flight;
		else {
			if (landing) return out;
			out.active = true;
			out.takeoffZ = out.apexZ = a.position.z;
		}
		if (a.position.z > out.apexZ) out.apexZ = a.position.z;
		if (b.position.z > out.apexZ) out.apexZ = b.position.z;
		out.drop = out.apexZ - b.position.z;
		out.seconds += dt;
		if (!landing) {
			out.descentSeconds = b.velocity.z < 0 ? out.descentSeconds + dt : 0;
			out.falling = b.velocity.z <= -kFallPoseSpeed && out.seconds >= kFallPoseSeconds
				&& (out.takeoffZ - b.position.z >= kFallPoseBelowTakeoff
					|| out.descentSeconds >= kFallPoseDescentSeconds);
		}
		return out;
	}
	enum LandingForecast { kUnchecked, kClear, kSoon, kUnknown };
	struct Presentation
	{
		Sample previous;
		float flightSeconds = 0, retry = 0;
		bool falling = false;
		LandingForecast forecast = kUnchecked;
	};
	template<class Query>
	inline bool PresentFall(Presentation& state, const Sample& sample,
		const Flight& flight, float dt, Query query)
	{
		if (!sample.valid || sample.state != kInAir || sample.supported || !flight.active
			|| !std::isfinite(dt) || dt <= 0 || dt > 0.1f) {
			state = {};
			return false;
		}
		if (!SameStep(state.previous, sample, dt) || flight.seconds < state.flightSeconds)
			state = {};
		state.previous = sample;
		state.flightSeconds = flight.seconds;
		state.retry -= dt;
		if (!state.falling && flight.falling && state.retry <= 0) {
			state.retry = kLandingProbeInterval;
			state.forecast = query();
			state.falling = state.forecast == kClear;
		}
		//once the fall owns presentation, keep it until contact or lost continuity.
		return state.falling;
	}
	struct Impact
	{
		Severity severity = kClean;
		float speed = 0;
		Vector normal;
		bool contact = false, landing = false;
		bool heavy = false;
	};
	inline bool WantsLandingPresentation(const Impact& impact, const Flight& flight)
	{
		return impact.heavy && flight.active && flight.falling;
	}
	inline Impact Landing(const Sample& a, const Sample& b, float dt)
	{
		Impact out;
		//jumping -> in-air applies the launch impulse, not a collision response.
		if (!a.continuous || !SameStep(a, b, dt) || a.state != kInAir
			|| (b.state != kOnGround && b.state != kInAir)) return out;
		Vector change = Sub(b.velocity, a.velocity);
		bool contact = b.supported;
		float length = Length(b.normal);
		Vector normal = length > 0.8f && length < 1.2f
			? Vector{b.normal.x/length, b.normal.y/length, b.normal.z/length} : Vector{};
		if (contact && b.landed && b.state == kOnGround && length > 0.8f && length < 1.2f) {
			//native landing can keep the incoming proxy velocity. the engine's
			//contact normal gives impact speed without requiring an immediate loss.
			out.contact = out.landing = true;
			out.normal = normal;
			float closing = -Dot(Sub(a.velocity, b.surfaceVelocity), normal);
			out.speed = closing > 0 ? closing : 0;
			out.severity = out.speed >= kCrashSpeed ? kCrash
				: out.speed >= kStumbleSpeed ? kStumble : kClean;
			out.heavy = out.speed >= kHeavySpeed;
			return out;
		}
		if (!contact || length <= 0.8f || length >= 1.2f) {
			//collision can remove velocity before supportedState catches up. gravity
			//alone cannot create an upward change or this much horizontal speed loss.
			float horizontalLoss = std::hypot(a.velocity.x, a.velocity.y)
				- std::hypot(b.velocity.x, b.velocity.y);
			if (change.z < 3.0f && horizontalLoss < 8.0f) return out;
			length = Length(change);
			if (length < 3.0f) return out;
			normal = {change.x/length, change.y/length, change.z/length};
		}
		out.contact = contact;
		out.normal = normal;
		Vector surface = contact ? b.surfaceVelocity : Vector{};
		float closing = -Dot(Sub(a.velocity, surface), normal);
		//a fast descent tangent to a steep slope is not a hard landing.
		float lost = Dot(change, normal);
		if (closing <= 0 || lost < 2.0f) return out;
		out.speed = closing < lost + 1.0f ? closing : lost + 1.0f;
		out.severity = out.speed >= kCrashSpeed ? kCrash
			: out.speed >= kStumbleSpeed ? kStumble : kClean;
		return out;
	}
	inline float RiderDamage(float impact)
	{
		float excess = impact > kDamageStartSpeed ? impact - kDamageStartSpeed : 0;
		return excess * excess * 1.5f;
	}
	inline bool TerrainMotion(const Sample& sample)
	{
		return sample.valid && sample.state == kInAir && Finite(sample.velocity)
			&& sample.velocity.z >= -3.0f && sample.velocity.z <= 1.0f;
	}

	inline void Control(LivingMount::State& state, LivingMount::Input& command,
		const Sample& sample, bool wasAirborne, float recoverySeconds, float walkSpeed, float topSpeed,
		bool nearGround = false)
	{
		if (sample.valid && (Air(sample) || wasAirborne))
			state.speed = (std::sin(state.heading) * sample.velocity.x
				+ std::cos(state.heading) * sample.velocity.y) * HavokBody::kMetresToGame;
		if (Air(sample)) {
			if (!sample.valid) state.speed = 0;
			bool terrain = nearGround && TerrainMotion(sample) && recoverySeconds <= 0;
			float steer = terrain ? command.steer : 0;
			command = {};
			command.coast = true;
			command.steer = steer;
			if (!terrain) {
				state.yawRate = 0;
				state.steerSide = 0;
			}
		}
		else if (recoverySeconds > 0) {
			command.sprint = false;
			command.forward = command.reverse = 0;
			command.brake = 0.25f;
			state.speed = LivingMount::Clamp(state.speed, -walkSpeed, walkSpeed);
			state.running = state.sprinting = state.cantering = state.galloping = false;
		}
		//native collision momentum must never become an unbounded riding command.
		float limit = std::isfinite(topSpeed) && topSpeed > 0 ? topSpeed : 0;
		state.speed = std::isfinite(state.speed) ? LivingMount::Clamp(state.speed, -limit, limit) : 0;
	}
}
