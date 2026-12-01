#pragma once

#include "ReinLaw.h"
#include <cmath>
#include <vector>

//pure-pursuit route follower for the npc driving prototype, engine-free so it can
//run under the offline harness. game units, fnv heading convention forward=(sin h, cos h)
namespace AiSteering
{
	struct Point { float x = 0, y = 0, z = 0; };

	enum Phase { kIdle, kDriving, kReversing, kDone, kAborted };

	//a named route point: announced as the ride passes it, a stop has the ride pull up there
	struct Mark {
		size_t point = 0;
		//seconds the ride stands at the mark, 0 passes it, below zero stands until the ride is sent on
		float wait = 0;
		char name[32] = {};
	};

	//the route's marks in route order and how far the ride is through them, RouteMarks.h runs them
	struct Marks {
		std::vector<Mark> list;
		//the first mark still ahead of the ride
		size_t next = 0;
		float clock = 0;
		bool standing = false;
		bool sentOn = false;
	};

	struct State
	{
		std::vector<Point> route;
		size_t cursor = 0;
		Phase phase = kIdle;
		float stuckTime = 0;
		float reverseTime = 0;
		float lastSteer = 0;
		int strikes = 0;
		const char* abortReason = "";
		//a route point short of the end the ride pulls up at, none past the route
		size_t stop = (size_t)-1;
		//pulled up at that point, the brake held until the stop is lifted
		bool standing = false;
		Marks marks;
	};

	//pace is the m/s a speed governor holds the ride to, zero when nothing governs it
	struct Command { float throttle = 0, brake = 0, reverse = 0, steer = 0, pace = 0; };

	inline float WrapPi(float a)
	{
		while (a > 3.14159265f) a -= 6.28318531f;
		while (a < -3.14159265f) a += 6.28318531f;
		return a;
	}

	inline float Clamp(float v, float lo, float hi)
	{
		return v < lo ? lo : v > hi ? hi : v;
	}

	inline float Dist2D(const Point& a, float x, float y)
	{
		float dx = a.x - x, dy = a.y - y;
		return std::sqrt(dx * dx + dy * dy);
	}

	//point dist ahead of the vehicle along the polyline, measured from the cursor
	inline Point Ahead(const State& s, float x, float y, float dist)
	{
		Point prev = { x, y, s.route[s.cursor].z };
		float acc = 0;
		for (size_t i = s.cursor; i < s.route.size(); i++) {
			const Point& next = s.route[i];
			float leg = Dist2D(next, prev.x, prev.y);
			if (leg > 0.01f && acc + leg >= dist) {
				float t = (dist - acc) / leg;
				return { prev.x + (next.x - prev.x) * t,
					prev.y + (next.y - prev.y) * t, next.z };
			}
			acc += leg;
			prev = next;
		}
		return s.route.back();
	}

	//held is a seat or action lock keeping the ride still, standing then is no stall. turn is the ride's own when it is a living mount
	inline Command Step(State& s, float x, float y, float heading, float speedMS,
		float cruiseMS, float dt, bool held = false, const ReinLaw::Turn& turn = {})
	{
		Command c;
		if (s.phase != kDriving && s.phase != kReversing) return c;
		if (!ReinLaw::Valid(turn)) return c;
		if (s.route.size() < 2) {
			s.phase = kAborted;
			s.abortReason = "route too short";
			return c;
		}
		size_t last = s.route.size() - 1;
		bool pullsUp = s.stop >= s.cursor && s.stop < last;
		if (pullsUp) last = s.stop;
		while (s.cursor < last && Dist2D(s.route[s.cursor], x, y) < 160.0f)
			s.cursor++;
		float toCursor = Dist2D(s.route[s.cursor], x, y);
		if (toCursor > 1400.0f) {
			s.phase = kAborted;
			s.abortReason = "left the route";
			return c;
		}
		float remaining = toCursor;
		for (size_t i = s.cursor + 1; i <= last && remaining < 3000.0f; i++)
			remaining += Dist2D(s.route[i], s.route[i - 1].x, s.route[i - 1].y);
		s.standing = s.standing && pullsUp && s.cursor >= last;
		if (s.cursor >= last && (s.standing || toCursor < 200.0f)) {
			c.brake = 1.0f;
			if (speedMS >= 0.6f) return c;
			if (pullsUp) s.standing = true;
			else {
				s.phase = kDone;
				c.brake = 0;
			}
			return c;
		}
		if (s.phase == kReversing) {
			s.reverseTime -= dt;
			c.reverse = 0.8f;
			c.steer = -s.lastSteer;
			if (s.reverseTime <= 0) {
				s.phase = kDriving;
				s.stuckTime = 0;
			}
			return c;
		}
		float look = Clamp(speedMS * 70.0f * 1.1f, 300.0f, 1200.0f);
		Point nearPt = Ahead(s, x, y, look);
		Point farPt = Ahead(s, x, y, look * 2.0f);
		float err = WrapPi(std::atan2(nearPt.x - x, nearPt.y - y) - heading);
		float errFar = WrapPi(std::atan2(farPt.x - x, farPt.y - y) - heading);
		c.steer = ReinLaw::Reined(turn) ? ReinLaw::Steer(turn, err, ReinLaw::Arc(speedMS * 70.0f, err, std::hypot(nearPt.x - x, nearPt.y - y))) : Clamp(err / 0.35f, -1.0f, 1.0f);
		s.lastSteer = c.steer;
		float bend = std::fabs(err) + 0.5f * std::fabs(errFar);
		float vT = cruiseMS * (1.0f - 0.55f * Clamp(bend / 1.1f, 0, 1.0f));
		if (vT < 3.0f) vT = 3.0f;
		if (remaining < 350.0f) {
			float arrive = remaining / 350.0f * 8.0f;
			if (arrive < 2.0f) arrive = 2.0f;
			if (vT > arrive) vT = arrive;
		}
		if (speedMS < vT) c.throttle = Clamp((vT - speedMS) * 0.6f, 0, 1.0f);
		else if (speedMS > vT + 1.2f) c.brake = Clamp((speedMS - vT) * 0.3f, 0, 1.0f);
		c.pace = vT;
		if (held) s.stuckTime = 0;
		else if (c.throttle > 0.3f && speedMS < 0.35f) {
			s.stuckTime += dt;
			if (s.stuckTime > 2.5f) {
				s.strikes++;
				if (s.strikes > 3) {
					s.phase = kAborted;
					s.abortReason = "stuck";
					return c;
				}
				s.phase = kReversing;
				s.reverseTime = 1.6f;
			}
		}
		else if (s.stuckTime > 0) s.stuckTime -= dt;
		return c;
	}

	struct PursuitTuning
	{
		float leadTimeMax = 1.2f;      //seconds of target velocity lead, capped
		float gapFull = 400.0f;        //beyond this, full throttle
		float gapEase = 120.0f;        //inside this, throttle eases toward rush
		float rushThrottle = 0.85f;    //never below this inside gapEase, ramming is the point
		float steerGain = 1.6f;        //steer per radian of heading error, clamped +-1
		float leash = 3000.0f;         //beyond this the chase is lost
		float leashTime = 4.0f;        //sustained beyond-leash time before aborting
		float leashGain = 70.0f; //closing speed in game units per second that keeps a beyond-leash chase alive
		float stuckSpeed = 1.5f;       //below this with throttle demanded counts as stuck
		float stuckTime = 2.0f;        //sustained stuck before a reverse recovery
		float reverseTime = 1.4f;      //length of one reverse recovery
		int maxStrikes = 4;            //reverse recoveries before giving up
		float interceptSmoothRate = 6.0f; //per-second low-pass rate on the intercept point
		float steerGainFarScale = 0.35f;  //gain multiplier at and beyond farGap
		float farGap = 1500.0f;           //gap where the far scale fully applies
		float steerDeadband = 0.015f;     //radians of heading error ignored beyond gapFull
		float throttleSteerLift = 0.9f;   //throttle shed per unit of commanded steer at speed
		float throttleFloor = 0.40f;      //lift never drops throttle below this
		float avoidGain = 1.2f;           //steer bias per unit of left-right clearance split
		float avoidBrakeClear = 0.30f;    //all feelers below this clear fraction = brake
		float avoidBrake = 0.60f;         //brake strength while boxed in
		ReinLaw::Turn turn; //the ride's own turn when it is a living mount
	};

	struct PursuitTarget
	{
		float x = 0, y = 0;            //target world position, game units
		float velX = 0, velY = 0;      //target world velocity, game units per second
		bool valid = false;
	};

	struct PursuitFeelers
	{
		//clear fraction of each forward feeler, 1 = unobstructed, only read when valid
		float left = 1.0f, centre = 1.0f, right = 1.0f;
		bool valid = false;
	};

	struct PursuitState
	{
		Phase phase = kIdle;
		float stuckTime = 0;
		float reverseTime = 0;
		float lostTime = 0;
		float lastGap = -1.0f;
		float lastSteer = 0;
		int strikes = 0;
		float aimX = 0, aimY = 0;      //low-passed intercept point, world units
		bool aimValid = false;
		const char* abortReason = "";
	};

	inline bool Finite(float v) { return std::isfinite(v); }

	inline bool FiniteTuning(const PursuitTuning& t)
	{
		return Finite(t.leadTimeMax) && Finite(t.gapFull) && Finite(t.gapEase)
			&& Finite(t.rushThrottle) && Finite(t.steerGain) && Finite(t.leash)
			&& Finite(t.leashTime) && Finite(t.leashGain) && Finite(t.stuckSpeed) && Finite(t.stuckTime)
			&& Finite(t.reverseTime) && Finite(t.interceptSmoothRate)
			&& Finite(t.steerGainFarScale) && Finite(t.farGap) && Finite(t.steerDeadband)
			&& Finite(t.throttleSteerLift) && Finite(t.throttleFloor)
			&& Finite(t.avoidGain) && Finite(t.avoidBrakeClear) && Finite(t.avoidBrake) && ReinLaw::Valid(t.turn);
	}

	//chase mode: the same follower geometry aimed at a moving target instead of a polyline
	inline Command Pursue(PursuitState& s, float x, float y, float heading, float speedMS,
		const PursuitTarget& target, const PursuitFeelers& feelers,
		const PursuitTuning& tuning, float dt, bool held = false)
	{
		Command c;
		if (!Finite(x) || !Finite(y) || !Finite(heading) || !Finite(speedMS)) return c;
		if (!(dt > 0) || dt > 0.2f) return c;
		if (!FiniteTuning(tuning)) return c;
		if (target.valid && (!Finite(target.x) || !Finite(target.y)
			|| !Finite(target.velX) || !Finite(target.velY))) return c;
		if (feelers.valid && (!Finite(feelers.left) || !Finite(feelers.centre)
			|| !Finite(feelers.right))) return c;
		if (s.phase != kDriving && s.phase != kReversing) return c;
		if (!target.valid) {
			s.aimValid = false;
			s.lostTime += dt;
			if (s.lostTime >= tuning.leashTime) {
				s.phase = kAborted;
				s.abortReason = "target lost";
			}
			return c;
		}
		float dx = target.x - x, dy = target.y - y;
		float gap = std::sqrt(dx * dx + dy * dy);
		//beyond the leash the chase is lost only while the hunter faces its target and fails to gain on it
		bool facing = std::fabs(WrapPi(std::atan2(dx, dy) - heading)) < 1.57079633f;
		bool gaining = s.lastGap >= 0 && (s.lastGap - gap) / dt > tuning.leashGain;
		s.lastGap = gap;
		if (gap <= tuning.leash) s.lostTime = 0;
		else if (facing && !gaining) {
			s.lostTime += dt;
			if (s.lostTime >= tuning.leashTime) {
				s.phase = kAborted;
				s.abortReason = "lost";
				return c;
			}
		}
		if (s.phase == kReversing) {
			s.reverseTime -= dt;
			c.reverse = 1.0f;
			c.steer = -s.lastSteer;
			if (s.reverseTime <= 0) {
				s.phase = kDriving;
				s.stuckTime = 0;
			}
			return c;
		}
		float closing = speedMS * 70.0f;
		if (closing < 1.0f) closing = 1.0f;
		float lead = gap / closing;
		if (lead > tuning.leadTimeMax) lead = tuning.leadTimeMax;
		float rawX = target.x + target.velX * lead;
		float rawY = target.y + target.velY * lead;
		if (!s.aimValid) {
			s.aimX = rawX;
			s.aimY = rawY;
			s.aimValid = true;
		}
		else {
			float k = Clamp(1.0f - std::exp(-tuning.interceptSmoothRate * dt), 0, 1.0f);
			s.aimX += (rawX - s.aimX) * k;
			s.aimY += (rawY - s.aimY) * k;
		}
		float toX = s.aimX - x, toY = s.aimY - y;
		//sitting on the intercept, atan2(0,0) would swing the wheel to a lock
		if (std::fabs(toX) > 0.01f || std::fabs(toY) > 0.01f) {
			float err = WrapPi(std::atan2(toX, toY) - heading);
			float span = tuning.farGap - tuning.gapFull;
			float farMix = span > 0.0001f ? Clamp((gap - tuning.gapFull) / span, 0, 1.0f)
				: (gap > tuning.gapFull ? 1.0f : 0);
			if (farMix > 0 && std::fabs(err) < tuning.steerDeadband) err = 0;
			c.steer = ReinLaw::Reined(tuning.turn) ? ReinLaw::Steer(tuning.turn, err, ReinLaw::Arc(speedMS * 70.0f, err, std::hypot(toX, toY)))
												   : Clamp(err * tuning.steerGain * (1.0f + (tuning.steerGainFarScale - 1.0f) * farMix), -1.0f, 1.0f);
		}
		if (gap >= tuning.gapFull) c.throttle = 1.0f;
		else if (gap <= tuning.gapEase) c.throttle = tuning.rushThrottle;
		else c.throttle = tuning.rushThrottle + (1.0f - tuning.rushThrottle)
			* (gap - tuning.gapEase) / (tuning.gapFull - tuning.gapEase);
		c.throttle = Clamp(c.throttle, 0, 1.0f);
		float lifted = c.throttle - tuning.throttleSteerLift * std::fabs(c.steer)
			* Clamp(speedMS / 20.0f, 0, 1.0f);
		if (lifted < tuning.throttleFloor) lifted = tuning.throttleFloor;
		if (lifted < c.throttle) c.throttle = Clamp(lifted, 0, 1.0f);
		//the stuck clock watches what the chase asked for, feelers must not fake it
		float demand = c.throttle;
		if (feelers.valid) {
			float left = Clamp(feelers.left, 0, 1.0f);
			float centre = Clamp(feelers.centre, 0, 1.0f);
			float right = Clamp(feelers.right, 0, 1.0f);
			//positive steer turns right in the fnv heading frame, so a clearer left
			//side wants a negative bias to lean into it
			float bias = tuning.avoidGain * (right - left) * (1.0f - centre);
			if (left < tuning.avoidBrakeClear && centre < tuning.avoidBrakeClear
				&& right < tuning.avoidBrakeClear) {
				c.brake = Clamp(tuning.avoidBrake, 0, 1.0f);
				c.throttle = Clamp(tuning.throttleFloor, 0, 1.0f);
				c.steer = Clamp(bias, -1.0f, 1.0f);
			}
			else c.steer = Clamp(c.steer + bias, -1.0f, 1.0f);
		}
		s.lastSteer = c.steer;
		if (held) s.stuckTime = 0;
		else if (demand > 0.3f && speedMS < tuning.stuckSpeed) {
			s.stuckTime += dt;
			if (s.stuckTime > tuning.stuckTime) {
				s.strikes++;
				if (s.strikes > tuning.maxStrikes) {
					s.phase = kAborted;
					s.abortReason = "wedged";
					return c;
				}
				s.phase = kReversing;
				s.reverseTime = tuning.reverseTime;
			}
		}
		else if (s.stuckTime > 0) s.stuckTime -= dt;
		return c;
	}
}
