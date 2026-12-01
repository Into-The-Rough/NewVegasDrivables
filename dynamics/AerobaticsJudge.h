#pragma once

#include <cmath>
#include <cstdio>

//rolls, loops and inverted flight for a plane flown by hand. a roll is a full turn about the
//nose without stopping or reversing, a loop is a full turn of nose-over pitch that passes nose up
//and upside down, inverted flight is time with the wings past 135 degrees of bank
namespace AerobaticsJudge
{
	constexpr float kPi = 3.14159265f;
	constexpr float kTurn = 2 * kPi;
	//rad/s below which the plane is no longer rolling or pitching through a manoeuvre
	constexpr float kRolling = 0.8f;
	constexpr float kPitching = 0.3f;
	//seconds a manoeuvre may pause before it is over
	constexpr float kPause = 0.4f;
	constexpr float kLoopPause = 0.8f;
	//body up world z past which the plane is upside down, and back above which it is not
	constexpr float kInvertedUp = -0.7f;
	constexpr float kUprightUp = -0.5f;
	//nose world z a loop must pass on its way over
	constexpr float kNoseUp = 0.7f;
	//shortest stretch upside down that is its own stunt, a loop's top lasts about a second
	constexpr float kMinInverted = 2.0f;

	enum Kind : unsigned char { kNone, kRolls, kLoop, kInverted };

	struct Frame
	{
		bool flying = false;
		bool crashed = false;
		//body rates, rad/s: roll positive right wing down, pitch positive nose up
		float rollRate = 0, pitchRate = 0;
		float upZ = 1, forwardZ = 0;
		float speed = 0;
		float dt = 0;
		//its own instruments read knots, miles an hour otherwise
		bool knots = true;
	};

	struct Result
	{
		Kind kind = kNone;
		unsigned count = 0;
		float seconds = 0;
		float speed = 0;
	};

	struct State
	{
		float roll = 0, rollPause = 0;
		float pitch = 0, pitchPause = 0;
		bool noseUp = false, overTop = false;
		unsigned loops = 0;
		float inverted = 0;
		bool upsideDown = false;
	};

	inline void Reset(State& s) { s = State(); }

	//one finished manoeuvre per call, the rest wait for the next frame
	inline bool Advance(State& s, const Frame& f, Result& out)
	{
		out = Result();
		if (!std::isfinite(f.dt) || f.dt <= 0 || f.dt > .25f || !std::isfinite(f.rollRate)
			|| !std::isfinite(f.pitchRate) || !std::isfinite(f.upZ) || !std::isfinite(f.forwardZ)) return false;
		if (!f.flying || f.crashed) { Reset(s); return false; }
		out.speed = f.speed;

		bool sameWay = s.roll == 0 || (s.roll > 0) == (f.rollRate > 0);
		if (std::fabs(f.rollRate) >= kRolling && sameWay) {
			s.roll += f.rollRate * f.dt;
			s.rollPause = 0;
		}
		else if (s.roll != 0 && ((s.rollPause += f.dt) > kPause || !sameWay)) {
			unsigned rolls = (unsigned)(std::fabs(s.roll) / kTurn);
			s.roll = 0;
			s.rollPause = 0;
			if (rolls) { out.kind = kRolls; out.count = rolls; return true; }
		}

		if (f.pitchRate >= kPitching) {
			s.pitch += f.pitchRate * f.dt;
			s.pitchPause = 0;
			if (f.forwardZ > kNoseUp) s.noseUp = true;
			if (s.noseUp && f.upZ < kInvertedUp) s.overTop = true;
			if (s.pitch >= kTurn) {
				bool loop = s.overTop;
				s.pitch -= kTurn;
				s.noseUp = s.overTop = false;
				if (loop) { out.kind = kLoop; out.count = ++s.loops; return true; }
			}
		}
		else if (s.pitch != 0 && (s.pitchPause += f.dt) > kLoopPause) {
			s.pitch = 0;
			s.pitchPause = 0;
			s.noseUp = s.overTop = false;
		}

		if (f.upZ < kInvertedUp) s.upsideDown = true;
		else if (f.upZ > kUprightUp) {
			float held = s.inverted;
			bool was = s.upsideDown;
			s.upsideDown = false;
			s.inverted = 0;
			if (was && held >= kMinInverted) { out.kind = kInverted; out.seconds = held; return true; }
		}
		if (s.upsideDown) s.inverted += f.dt;
		return false;
	}

	inline void Describe(const Result& r, bool knots, char* eyebrow, size_t eyebrowSize, char* title,
		size_t titleSize, char* body, size_t bodySize)
	{
		snprintf(eyebrow, eyebrowSize, "Stunt");
		if (r.kind == kRolls)
			r.count == 1 ? snprintf(title, titleSize, "Roll") : snprintf(title, titleSize, "%u rolls in a row", r.count);
		else if (r.kind == kLoop)
			r.count == 1 ? snprintf(title, titleSize, "Loop") : snprintf(title, titleSize, "Loop number %u", r.count);
		else snprintf(title, titleSize, "Inverted for %.1f s", r.seconds);
		snprintf(body, bodySize, knots ? "at %.0f knots" : "at %.0f mph", r.speed * (knots ? 1.94384f : 2.23694f));
	}
}
