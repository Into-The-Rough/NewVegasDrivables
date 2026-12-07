#pragma once

#include <cmath>

//kick propulsion for rigid deck profiles. a board coasts on rolling and aero drag,
//thrust is a foot pushing the ground on a cadence, so wheel grip never gates it.
//the caller owns steering and lateral, this model is longitudinal only.
namespace DeckDynamics
{
	struct Params
	{
		float mass = 95.0f;		//board plus rider, the foot pushes both
		float kickForce = 620.0f;		//foot push during the drive window, newtons
		float kickTopSpeed = 11.0f;		//m/s where a foot can no longer add speed
		float kickDriveTime = 0.30f;	//seconds of ground push within a cycle
		float kickCadence = 0.85f;		//seconds per cycle, matches the kick anim
		float sprintScale = 1.6f;		//boost key multiplies the push
		float aeroDrag = 0.46f;			//newtons per (m/s)^2
		float rollingHard = 12.0f;		//newtons on road-like ground
		float rollingSoft = 60.0f;		//newtons on soft ground, gravel eats a board
		float brakeForce = 320.0f;		//newtons of foot drag
		float reverseSpeed = 2.0f; //m/s a backward push reaches
	};

	struct State
	{
		float kickPhase = -1.0f;	//negative idle, else 0..cadence
		bool backWasHeld = false;
		bool reversing = false; //the back key is pushing backwards, not braking
		float velocity = 0; //last commanded speed along the board
		bool groundedLastStep = false;
		bool sketchyLanding = false;
		bool kickActive = false;	//true through the drive window, anim and audio read it
	};

	struct Output
	{
		float accel = 0;		//m/s^2 applied inside the model this frame
		bool kickStarted = false;
	};

	inline float Clamp(float value, float low, float high)
	{
		return value < low ? low : (value > high ? high : value);
	}

	//m/s of forward roll under which a fresh press of the back key pushes backwards, over it the key is the foot brake
	constexpr float kReverseHandover = 0.3f;

	constexpr float kSketchySpeedScale = 0.72f;

	inline float RollingSpeed(const State& s, float seed, float solved, float left, float dt)
	{
		if (!s.groundedLastStep || s.sketchyLanding || !(dt > 0 && dt <= 0.2f)
			|| !std::isfinite(seed) || !std::isfinite(left) || !std::isfinite(s.velocity)
			|| seed * s.velocity <= 0 || solved * s.velocity <= 0) return solved;
		//a small change between the last command and the body's next readback is taken back out either way: contact
		//friction's nibble, and a slope's pull on the body, which the grade term carries
		float drift = std::fabs(seed) - std::fabs(s.velocity), size = std::fabs(drift);
		float frictionStep = 9.81f * dt;
		float undo = std::fmin(size, 3 * frictionStep - size);
		undo = std::fmin(undo, frictionStep - std::fabs(left));
		undo = std::fmin(undo, drift > 0 ? std::fabs(solved) : std::fabs(seed));
		return undo > 0 ? solved - std::copysign(undo, drift > 0 ? s.velocity : -s.velocity) : solved;
	}

	inline Output Advance(State& s, const Params& p, bool kickHeld, bool backHeld, bool sprintHeld,
		bool brakeHeld, bool grounded, float measuredSpeed, bool softSurface,
		float outsideAccel, float dt)
	{
		Output out;
		if (!(dt > 0) || dt > 0.2f || !std::isfinite(measuredSpeed)
			|| !std::isfinite(outsideAccel)) return out;
		s.velocity = s.sketchyLanding ? measuredSpeed * kSketchySpeedScale : measuredSpeed;
		s.sketchyLanding = false;
		s.groundedLastStep = grounded;
		float forwardSpeed = s.velocity;
		float mass = p.mass > 1.0f ? p.mass : 1.0f;
		//braking to a stop stays a stop, the key pressed again from there pushes backwards
		if (!backHeld) s.reversing = false;
		else if (!s.backWasHeld && forwardSpeed < kReverseHandover) s.reversing = true;
		s.backWasHeld = backHeld;
		bool reverse = s.reversing && !kickHeld;
		kickHeld = kickHeld || reverse;
		if (s.kickPhase >= 0) {
			s.kickPhase += dt;
			if (s.kickPhase >= p.kickCadence)
				s.kickPhase = kickHeld && grounded ? s.kickPhase - p.kickCadence : -1.0f;
		}
		else if (kickHeld && grounded) {
			s.kickPhase = 0;
			out.kickStarted = true;
		}
		s.kickActive = s.kickPhase >= 0 && s.kickPhase < p.kickDriveTime && grounded;
		float force = 0;
		if (s.kickActive && reverse) {
			float top = p.reverseSpeed > 0.5f ? p.reverseSpeed : 0.5f;
			force = -p.kickForce * Clamp(1.0f + forwardSpeed / top, 0, 1.0f);
		} else if (s.kickActive) {
			float top = p.kickTopSpeed > 1.0f ? p.kickTopSpeed : 1.0f;
			force = p.kickForce * (sprintHeld ? p.sprintScale : 1.0f)
				* Clamp(1.0f - forwardSpeed / top, 0, 1.0f);
		}
		if (grounded) {
			float rolling = softSurface ? p.rollingSoft : p.rollingHard;
			float resist = rolling + p.aeroDrag * forwardSpeed * forwardSpeed;
			if (brakeHeld || (backHeld && !s.reversing)) resist += p.brakeForce;
			//resistance opposes motion and never reverses it within a frame
			float sign = forwardSpeed > 0 ? 1.0f : (forwardSpeed < 0 ? -1.0f : 0);
			float maxStop = std::fabs(forwardSpeed) * mass / dt;
			if (resist > maxStop) resist = maxStop;
			force -= resist * sign;
		}
		out.accel = force / mass + outsideAccel;
		s.velocity += out.accel * dt;
		return out;
	}
}
