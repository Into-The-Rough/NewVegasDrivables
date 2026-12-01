#pragma once
#include <cmath>

//a foot off the peg and onto the ground at a crawl, the inside foot through a slow
//turn and either foot at a standstill, the planted foot also opens the crawl steering
namespace MotorcycleDab {
	struct Tuning {
		float enterSpeed = 0; //units per second, a turn puts the foot down below this, 0 disables
		float exitSpeed = 0; //units per second, the foot lifts above this
		float stopEnter = 35.0f; //a standstill always has a foot down
		float stopExit = 84.0f;
		float leanEnter = 0.14f; //sine of the lean plus the weighted fork turn, filtered
		float leanExit = 0.06f;
		float turnWeight = 0.35f;
		float leanFilter = 10.0f; //1/s the lean signal is smoothed before it is judged
		float downRate = 2.5f; //weight per second, linear, the ease is applied on top
		float upRate = 2.0f;
		float holdDown = 0.5f; //s a planted foot stays before it may lift
		float holdUp = 0.35f; //s a lifted foot stays on the peg before it may plant again
		float groundGrace = 0.3f; //s a planted foot keeps its last floor when the probes drop out
		float pivot = 0; //0..1, how far the planted foot opens the crawl lock toward the profile lock
		float legOutSpeed = 0; //units per second, a committed corner throws the inside leg out below this, 0 disables
		float legOutLeanEnter = 0.28f; //sine of the lean that counts as committed
		float legOutLeanExit = 0.18f;
		float grip = 0; //lateral g share the leg out adds to the steering envelope
	};

	struct State {
		int side = 0; //-1 left, 1 right
		float weight = 0;
		float lean = 0; //filtered lean the decisions read
		float held = 0; //s since the foot last committed or released
		float groundLoss = 0; //s the probes have been out while a foot is down
	};

	struct Signals {
		float dt = 0;
		float speed = 0; //units per second, unsigned
		float lean = 0; //sine of the roll plus the weighted fork turn, positive toward leanSide
		int leanSide = 0; //the foot a positive lean asks for
		bool grounded = false;
		bool reachable = true; //the chosen foot can reach the floor this frame
	};

	inline bool Enabled(const Tuning& t)
	{
		return std::isfinite(t.enterSpeed) && t.enterSpeed > 0;
	}

	inline int Want(const State& s, const Tuning& t, const Signals& in)
	{
		if (!Enabled(t) || !in.grounded || !std::isfinite(in.speed) || !std::isfinite(s.lean)) return 0;
		bool slow = in.speed < (s.side ? t.exitSpeed : t.enterSpeed);
		bool leaning = std::fabs(s.lean) > (s.side ? t.leanExit : t.leanEnter);
		int leanSide = s.lean >= 0 ? in.leanSide : -in.leanSide;
		if (slow && leaning) return leanSide;
		bool fast = std::isfinite(t.legOutSpeed) && t.legOutSpeed > 0
			&& in.speed < t.legOutSpeed * (s.side ? 1.15f : 1.0f);
		bool committed = std::fabs(s.lean) > (s.side ? t.legOutLeanExit : t.legOutLeanEnter);
		if (fast && committed) return leanSide;
		bool stopped = in.speed < (s.side ? t.stopExit : t.stopEnter);
		if (stopped) return s.side ? s.side : leanSide;
		return 0;
	}

	//the lean is smoothed before Want reads it, a one frame wobble never moves a foot
	inline void Filter(State& s, const Tuning& t, const Signals& in)
	{
		if (!std::isfinite(in.dt) || in.dt <= 0.001f || in.dt >= 0.1f) return;
		float lean = std::isfinite(in.lean) ? in.lean : 0;
		float k = in.dt * t.leanFilter;
		s.lean += (lean - s.lean) * (k > 1.0f ? 1.0f : k);
		s.held += in.dt;
	}

	//a planted foot rides out a probe dropout on its last floor, the grace runs out and it lifts
	inline bool HoldGround(State& s, const Tuning& t, bool grounded, float dt)
	{
		if (grounded || !(dt > 0)) {
			s.groundLoss = 0;
			return grounded;
		}
		if (!s.side || s.weight <= 0) {
			s.groundLoss = 0;
			return false;
		}
		s.groundLoss += dt;
		return s.groundLoss < t.groundGrace;
	}

	inline void Step(State& s, const Tuning& t, const Signals& in)
	{
		int want = Want(s, t, in);
		if (want && !in.reachable) want = 0;
		if (!std::isfinite(in.dt) || in.dt <= 0.001f || in.dt >= 0.1f) return;
		//a foot that just went down stays down, one that just lifted stays up
		if (s.side && !want && s.held < t.holdDown && in.grounded) want = s.side;
		if (!s.side && want && s.held < t.holdUp) want = 0;
		if (want != s.side && s.weight < 0.05f) {
			if ((want != 0) != (s.side != 0)) s.held = 0;
			s.side = want;
		}
		float goal = want && want == s.side ? 1.0f : 0;
		float step = in.dt * (goal > s.weight ? t.downRate : t.upRate);
		if (std::fabs(goal - s.weight) <= step) s.weight = goal;
		else s.weight += goal > s.weight ? step : -step;
		if (s.weight <= 0) {
			s.weight = 0;
			if (!want && s.side) {
				s.side = 0;
				s.held = 0;
			}
		}
	}

	//0 planted on the road at walking pace, 1 thrown out and skimming above the exit speed
	inline float LegOut(const Tuning& t, float speed)
	{
		if (!std::isfinite(speed) || !std::isfinite(t.exitSpeed) || t.exitSpeed <= 0) return 0;
		float air = (speed - t.exitSpeed * 0.5f) / (t.exitSpeed * 0.5f);
		return air < 0 ? 0 : air > 1 ? 1
									 : air;
	}

	//the steering envelope scale while the leg is out, a flat tracker's steadying foot
	inline float GripScale(float grip, float legOut)
	{
		if (!std::isfinite(grip) || !std::isfinite(legOut) || grip <= 0 || legOut <= 0) return 1;
		legOut = legOut > 1 ? 1 : legOut;
		grip = grip > 0.5f ? 0.5f : grip;
		return 1 + grip * legOut;
	}

	//the crawl lock the rider can hold with a foot on the ground, the planted foot
	//steadies a lean the bars alone would tip over
	inline float CrawlLock(float riderLock, float profileLock, float footDown)
	{
		if (!std::isfinite(riderLock)) return 0;
		if (!std::isfinite(profileLock) || !std::isfinite(footDown) || profileLock <= riderLock) return riderLock;
		footDown = footDown < 0 ? 0 : footDown > 1 ? 1
												   : footDown;
		return riderLock + (profileLock - riderLock) * footDown;
	}
}
