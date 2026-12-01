#pragma once
#include <cmath>

//in the air the rider throws the tail out with the bars and brings it back, a tail still out at
//touchdown or a sideways landing shakes the bars, a tank slapper that dies out in a second
namespace Drivables::MotorcycleWhipPolicy {
	constexpr float kMaxAngle = 0.6f; //rad the tail swings out at full steer
	constexpr float kOutRate = 2.4f; //rad/s the tail swings out
	constexpr float kBackRate = 3.2f; //rad/s it comes back when the bars centre
	constexpr float kGroundRate = 8.0f; //rad/s a whip left at touchdown snaps straight
	constexpr float kRollShare = 0.55f; //roll per rad of whip
	constexpr float kCrooked = 0.2f; //rad of whip at touchdown that lands crooked
	constexpr float kSideslip = 0.22f; //rad of sideslip at touchdown that lands crooked
	constexpr float kStraightened = 0.3f; //rad of peak whip that counts as a trick when brought back
	constexpr float kSlapperHz = 6.0f;
	constexpr float kSlapperDecay = 3.0f; //1/s
	constexpr float kSlapperYaw = 0.12f; //rad of bar wag at full amplitude
	constexpr float kSlapperSteer = 0.35f; //steer input share at full amplitude
	constexpr float kSlapperTime = 1.4f; //s until the wag is spent

	inline float Unit(float x) { return !(x > 0) ? 0 : x > 1 ? 1
															 : x; }

	inline float Approach(float value, float target, float rate, float dt)
	{
		float step = rate * dt;
		if (std::fabs(target - value) <= step) return target;
		return value + (target > value ? step : -step);
	}

	struct State {
		float angle = 0, peak = 0;
		float slapper = 0, slapperTime = 0;
		bool airborne = false;
	};

	//per frame, steer is the bar input -1..1, airborne true with every wheel clear
	inline void Air(State& s, bool airborne, float steer, float dt)
	{
		if (!(dt > 0)) return;
		if (dt > 0.05f) dt = 0.05f;
		if (airborne) {
			if (!s.airborne) s.peak = 0;
			s.airborne = true;
			float target = -(steer < -1 ? -1 : steer > 1 ? 1
														 : steer)
				* kMaxAngle;
			bool outward = std::fabs(target) > std::fabs(s.angle);
			s.angle = Approach(s.angle, target, outward ? kOutRate : kBackRate, dt);
			if (std::fabs(s.angle) > s.peak) s.peak = std::fabs(s.angle);
		} else {
			s.airborne = false;
			s.angle = Approach(s.angle, 0, kGroundRate, dt);
		}
		if (s.slapper > 0) {
			s.slapperTime += dt;
			if (s.slapperTime >= kSlapperTime) {
				s.slapper = 0;
				s.slapperTime = 0;
			}
		}
	}

	//at touchdown, true when a whip was thrown and brought back straight
	inline bool Land(State& s, float sideslip)
	{
		float whip = std::fabs(s.angle);
		float slip = std::isfinite(sideslip) ? std::fabs(sideslip) : 0;
		bool crooked = whip > kCrooked || slip > kSideslip;
		if (crooked) {
			s.slapper = Unit(whip / kMaxAngle + slip / 0.5f);
			s.slapperTime = 0;
		}
		bool trick = s.peak > kStraightened && !crooked;
		s.peak = 0;
		s.airborne = false;
		return trick;
	}

	inline float Wag(const State& s)
	{
		if (s.slapper <= 0) return 0;
		return s.slapper * std::sin(6.2831853f * kSlapperHz * s.slapperTime) * std::exp(-kSlapperDecay * s.slapperTime);
	}

	inline float Yaw(const State& s) { return s.angle + Wag(s) * kSlapperYaw; }

	inline float Roll(const State& s) { return s.angle * kRollShare; }

	inline float Steer(const State& s) { return Wag(s) * kSlapperSteer; }
}
