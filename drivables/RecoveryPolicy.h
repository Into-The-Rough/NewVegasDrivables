#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace RecoveryPolicy
{
	constexpr float kRecoverySeconds = 1.0f;
	constexpr float kStuckEffortSeconds = 0.5f;
	//a driver still trying to move after this long is told how to recover
	constexpr float kStuckHintSeconds = 2.0f;
	//a press without proof waits this long for the driver to show the car is stuck
	constexpr float kArmSeconds = 6.0f;
	constexpr float kMovingSpeed = 1.0f;
	constexpr float kGroundRockSpeed = 1.25f;
	constexpr float kSettledAngularSpeed = 1.0f;
	constexpr float kOverturnedUp = 0.65f;
	constexpr float kProgressDistance = 35.0f;
	//a recovery's origin and destination are not offered again for a while, so a second press moves on
	constexpr float kAvoidRadius = 50.0f;
	constexpr float kAvoidSeconds = 120.0f;
	constexpr unsigned kAvoidCapacity = 8;
	//stuck again this close to where a recovery left the car, the whole patch is avoided, wider each time
	constexpr float kRestuckDistance = 150.0f;
	constexpr float kRestuckRadius = 150.0f;
	constexpr float kRestuckMaximumRadius = 1200.0f;
	//effort is counted in frames, a frame short of the proof is the same proof
	constexpr float kEffortTolerance = 0.02f;

	struct Pose
	{
		float x = 0, y = 0, z = 0, yaw = 0;
	};

	inline bool Finite(const Pose& p)
	{
		return std::isfinite(p.x) && std::isfinite(p.y)
			&& std::isfinite(p.z) && std::isfinite(p.yaw);
	}

	inline float Distance(const Pose& a, const Pose& b)
	{
		float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
		return std::sqrt(x * x + y * y + z * z);
	}

	enum class Cause { Automatic, Script, Manual };
	enum class Action { None, Reset, Right, Backtrack };
	enum class Reason { Healthy, Moving, Airborne, Settling, Flight, Race,
		Unavailable,
		Flipped,
		Stuck,
		Spin,
		Void,
		Invalid,
		Combat
	};

	struct Sample
	{
		Pose pose;
		std::uint32_t vehicle = 0, cell = 0, world = 0;
		float speed = 0, vertical = 0, angular = 0, up = 1;
		float forward = 0, reverse = 0;
		bool available = false, valid = false, supported = false, stableWheels = false;
		bool transient = false, braked = false, powered = false;
		bool flight = false, race = false, noFloor = false, belowTerrain = false;
		bool combat = false;
	};

	//a racer on its roof is righted in half the time and while it is still sliding slowly,
	//a race is no place to wait for an upturned car to come to rest
	inline bool FlippedRacer(const Sample& in) { return in.race && in.up < kOverturnedUp; }
	inline float SettleSeconds(const Sample& in) { return FlippedRacer(in) ? kRecoverySeconds * .5f : kRecoverySeconds; }
	inline float MovingSpeed(const Sample& in) { return FlippedRacer(in) ? kMovingSpeed * 2 : kMovingSpeed; }
	struct Breadcrumb { Pose pose; float time = 0; };
	inline bool Valid(const Sample& in)
	{
		return in.valid && Finite(in.pose) && std::isfinite(in.speed) && in.speed >= 0
			&& std::isfinite(in.vertical) && std::isfinite(in.angular) && in.angular >= 0
			&& std::isfinite(in.up) && in.up >= -1.01f && in.up <= 1.01f
			&& std::isfinite(in.forward) && std::isfinite(in.reverse);
	}
	struct Decision { Action action = Action::None; Reason reason = Reason::Unavailable; };

	struct State
	{
		Sample latest;
		Pose anchor;
		Breadcrumb trail[8];
		unsigned count = 0;
		struct Avoidance {
			Pose pose;
			float time = 0, radius = 0;
		};
		Avoidance avoid[kAvoidCapacity];
		unsigned avoidCount = 0, restuck = 0;
		float time = 0, settled = 0, stable = 0, still = 0;
		float demand = 0, forwardTime = 0, reverseTime = 0, armed = 0;
		float spin = 0, spinReference = 0, descent = 0, below = 0;
		bool initialized = false, resetTried = false;
		Decision pending;
		Pose target;
		Pose requestPose;
		unsigned targetIndex = 0;
	};

	//an exterior is one place across its cells, an interior is its own cell
	inline bool SamePlace(const Sample& a, const Sample& b)
	{
		return a.vehicle == b.vehicle && a.world == b.world && (a.world || a.cell == b.cell);
	}

	inline void ClearAttempt(State& s)
	{
		s.demand = s.forwardTime = s.reverseTime = s.armed = 0;
		s.resetTried = false;
	}

	inline void Observe(State& s, const Sample& in, float dt, bool fading)
	{
		if (!std::isfinite(dt) || dt <= 0 || dt > 0.11f) return;
		if (!s.initialized || !SamePlace(s.latest, in)) {
			s = State();
			s.initialized = true;
			s.anchor = in.pose;
		}
		s.latest = in;
		s.time += dt;
		if (s.armed > 0) s.armed = (std::max)(0.0f, s.armed - dt);
		if (!Valid(in) || !in.available || in.flight || (in.race && in.up >= kOverturnedUp)) {
			s.settled = s.stable = s.still = s.spin = s.descent = s.below = 0;
			ClearAttempt(s);
			return;
		}
		bool calm = in.supported && !in.transient && std::fabs(in.vertical) < kGroundRockSpeed;
		bool stableMotion = calm && std::fabs(in.vertical) < 0.5f;
		s.settled = calm ? s.settled + dt : 0;
		s.still = calm && in.speed < MovingSpeed(in) && in.angular < kSettledAngularSpeed ? s.still + dt : 0;
		if (!Finite(s.anchor) || Distance(in.pose, s.anchor) > kProgressDistance) {
			ClearAttempt(s);
			s.anchor = in.pose;
		}
		//the proof that the car is stuck lasts until it makes progress, a pause or a jolt is not progress
		bool forward = in.forward > 0.5f && in.reverse < 0.1f;
		bool reverse = in.reverse > 0.5f && in.forward < 0.1f;
		//contact rocking below the recovery motion limit is not meaningful progress.
		bool demand = calm && in.up >= kOverturnedUp && in.speed < kMovingSpeed
			&& in.angular < kSettledAngularSpeed && in.powered && !in.braked;
		if (!fading && demand) {
			if (forward || reverse) s.demand += dt;
			if (forward) s.forwardTime += dt;
			if (reverse) s.reverseTime += dt;
		}
		bool spinning = stableMotion && in.speed < 0.35f && in.angular > 2
			&& in.forward < 0.1f && in.reverse < 0.1f && !in.braked;
		if (!spinning || in.angular < s.spinReference * 0.95f) {
			s.spin = 0;
			s.spinReference = in.angular;
		}
		else {
			if (!s.spin) s.spinReference = in.angular;
			s.spin += dt;
		}
		bool falling = !in.supported && in.vertical < -1 && in.noFloor;
		s.descent = falling ? s.descent + dt : 0;
		s.below = falling && in.belowTerrain ? s.below + dt : 0;
		bool stable = stableMotion && in.stableWheels && in.up > 0.94f
			&& in.angular < 0.3f && !fading;
		s.stable = stable ? s.stable + dt : 0;
		//each breadcrumb is a place the car stood on its wheels, not a link in a route
		if (s.stable >= 1.5f && (!s.count || Distance(in.pose, s.trail[0].pose) >= 125)) {
			if (s.count < 8) ++s.count;
			for (unsigned i = s.count - 1; i > 0; --i) s.trail[i] = s.trail[i - 1];
			s.trail[0] = { in.pose, s.time };
		}
	}

	inline bool UsableTrail(const State& s, unsigned i)
	{
		return i < s.count && Finite(s.trail[i].pose)
			&& s.time - s.trail[i].time <= 120;
	}

	inline Decision Classify(const State& s, const Sample& in)
	{
		if (!s.initialized || !SamePlace(s.latest, in)) return {};
		if (in.race && (!Valid(in) || in.up >= kOverturnedUp)) return { Action::None, Reason::Race };
		if (in.flight) return { Action::None, Reason::Flight };
		if (!in.available) return {};
		if (!Valid(in))
			return { UsableTrail(s, 0) ? Action::Backtrack : Action::None, Reason::Invalid };
		bool voidFall = !in.race && UsableTrail(s, 0) && !in.supported && in.noFloor
			&& in.vertical < -1 && ((in.belowTerrain && s.below >= 2)
				|| (s.descent >= 8 && s.trail[0].pose.z - in.pose.z > 3000));
		if (voidFall) return { Action::Backtrack, Reason::Void };
		//a fall through the world is a fault to undo, every other recovery waits for the fight to end
		if (in.combat) return {Action::None, Reason::Combat};
		if (in.speed >= MovingSpeed(in))
			return { Action::None, in.supported ? Reason::Moving : Reason::Airborne };
		if (!in.supported) return { Action::None, Reason::Airborne };
		if (in.transient || std::fabs(in.vertical) >= kGroundRockSpeed || s.settled < SettleSeconds(in))
			return { Action::None, Reason::Settling };
		if (!in.race && std::fabs(in.vertical) < 0.5f && in.speed < 0.35f
			&& in.angular > 2 && s.spin >= 6 && in.forward < 0.1f && in.reverse < 0.1f && !in.braked)
			return { Action::Reset, Reason::Spin };
		if (s.still < SettleSeconds(in) || in.angular >= kSettledAngularSpeed)
			return { Action::None, Reason::Settling };
		if (in.up < kOverturnedUp) return { Action::Right, Reason::Flipped };
		if (in.powered && s.demand + kEffortTolerance >= kStuckEffortSeconds)
			return { Action::Backtrack, Reason::Stuck };
		return { Action::None, Reason::Healthy };
	}

	inline bool Avoided(const State& s, const Pose& at)
	{
		for (unsigned i = 0; i < s.avoidCount; ++i) {
			float x = at.x - s.avoid[i].pose.x, y = at.y - s.avoid[i].pose.y;
			float r = s.avoid[i].radius;
			if (s.time - s.avoid[i].time <= kAvoidSeconds && x * x + y * y < r * r)
				return true;
		}
		return false;
	}

	inline void Avoid(State& s, const Pose& at, float radius = kAvoidRadius)
	{
		if (!Finite(at) || !std::isfinite(radius)) return;
		if (s.avoidCount < kAvoidCapacity) ++s.avoidCount;
		for (unsigned i = s.avoidCount - 1; i > 0; --i) s.avoid[i] = s.avoid[i - 1];
		s.avoid[0] = {at, s.time, radius};
	}

	//a press made before the proof is honoured once the proof arrives
	inline bool ArmedReady(const State& s)
	{
		return s.armed > 0 && Classify(s, s.latest).action != Action::None;
	}

	inline bool LooksStuck(const State& s)
	{
		return s.initialized && !s.latest.combat && s.demand >= kStuckHintSeconds;
	}

	inline void Committed(State& s, Action action, const Pose& origin, const Pose& target)
	{
		s.pending = {};
		s.demand = s.forwardTime = s.reverseTime = s.spin = s.still = s.settled = s.armed = 0;
		if (action == Action::Reset) {
			s.resetTried = true;
			return;
		}
		s.resetTried = false;
		//avoid[0] is the last recovery's destination
		bool again = s.avoidCount && s.time - s.avoid[0].time <= kAvoidSeconds
			&& std::hypot(origin.x - s.avoid[0].pose.x, origin.y - s.avoid[0].pose.y) < kRestuckDistance;
		s.restuck = again ? s.restuck + 1 : 0;
		float patch = s.restuck
			? (std::min)(kRestuckMaximumRadius, kRestuckRadius * std::ldexp(1.0f, (int)(std::min)(s.restuck, 8u) - 1))
			: kAvoidRadius;
		Avoid(s, origin, patch);
		Avoid(s, target);
	}
}
