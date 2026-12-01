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
		float velocity = 0;			//m/s, the model owns it and the body follows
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

	//m/s^2 a turning board trades between the speed along it and its sideways slide.
	//the back wheels roll along the board, so only their own sideways speed is turned out of it
	inline float TurnExchange(float yawRate, float left, float rearDistance)
	{
		if (!std::isfinite(yawRate) || !std::isfinite(left) || !std::isfinite(rearDistance)) return 0;
		return yawRate * (left - yawRate * rearDistance);
	}

	//measuredSpeed re-seeds the model when the world overrules it, a collision or a
	//physics event is truth, contact friction nibbling at a crawl is not
	inline Output Advance(State& s, const Params& p, bool kickHeld, bool backHeld, bool sprintHeld,
		bool brakeHeld, bool grounded, float measuredSpeed, bool softSurface,
		float outsideAccel, float dt)
	{
		Output out;
		if (!(dt > 0) || dt > 0.2f || !std::isfinite(measuredSpeed)
			|| !std::isfinite(outsideAccel)) return out;
		if (!std::isfinite(s.velocity)
			|| std::fabs(measuredSpeed - s.velocity) > 2.0f)
			s.velocity = measuredSpeed;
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
