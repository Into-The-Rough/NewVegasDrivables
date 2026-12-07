#pragma once

#include <cmath>

//a board on a slope. its speed model overwrites what gravity did to the body along the slope each frame, so the model is
//told the pull along the nose itself. where the board stalls on a slope it pivots half a turn and rolls down nose first.
//a rider crouched through a ramp's curve pumps speed out of it
namespace DeckSlope {
	//m/s2, a ride falls at twice real gravity and slopes pull as hard
	constexpr float kGravity = 19.62f;
	//m/s forward under which a board on a slope has stalled, and backward up to which it may still pivot
	constexpr float kStallSpeed = 0.6f;
	constexpr float kRollBack = 1.5f;
	//the nose's climb as a sine from which a stall is on a slope, about 20 degrees. the foot of a ramp's curve is
	//under it, a board that stalls there rolls back
	constexpr float kTurnSlope = 0.34f;
	//a bicycle's brakes hold it on a bank its tyres grip, it turns round from about 35 degrees
	constexpr float kCycleTurnSlope = 0.57f;
	constexpr float kTurnSeconds = 0.45f;
	constexpr float kPi = 3.14159265f;
	//a pump's drive is this share of how hard the curve presses the rider, the speed times the rate the board pitches up
	//along its travel. it fades out toward the most a pump reaches
	constexpr float kPumpShare = 0.16f;
	constexpr float kPumpTopSpeed = 13.0f;
	//rad/s of pitching under which a curve is a bump, m/s under which the board is crawling
	constexpr float kPumpMinPitch = 0.35f;
	constexpr float kPumpMinSpeed = 1.5f;

	//noseZ is the vertical part of the board's unit nose, positive uphill. m/s2 along the nose
	inline float Acceleration(float noseZ)
	{
		if (!std::isfinite(noseZ)) return 0;
		if (noseZ > 1.0f) noseZ = 1.0f;
		else if (noseZ < -1.0f) noseZ = -1.0f;
		return -kGravity * noseZ;
	}

	//speed is m/s along the nose, pitchUp the rad/s its nose rises. m/s2 along the nose, 0 unless the rider is crouched
	//and the end the board travels toward is rising
	inline float Pump(float speed, float pitchUp, bool crouched)
	{
		if (!crouched || !std::isfinite(speed) || !std::isfinite(pitchUp)) return 0;
		float way = speed >= 0 ? 1.0f : -1.0f;
		float fast = std::fabs(speed), curve = pitchUp * way;
		if (curve < kPumpMinPitch || fast < kPumpMinSpeed || fast >= kPumpTopSpeed) return 0;
		return way * kPumpShare * fast * curve * (1.0f - fast / kPumpTopSpeed);
	}

	//the climb of the surface along a ride's nose: the unit nose laid into the plane under it, its vertical part.
	//a nose standing off the surface, within 30 degrees of its up, lies along no slope
	inline float SurfaceClimb(const float nose[3], const float up[3])
	{
		float along = nose[0] * up[0] + nose[1] * up[1] + nose[2] * up[2];
		float x = nose[0] - up[0] * along, y = nose[1] - up[1] * along, z = nose[2] - up[2] * along;
		float length = std::sqrt(x * x + y * y + z * z);
		if (!std::isfinite(length) || length < 0.5f) return 0;
		return z / length;
	}

	struct Turn {
		bool active = false;
		float time = 0, direction = 0;
	};

	struct TurnInput {
		//m/s along the nose, the nose's climb, the steer keys with right positive, rad/s the board already turns anticlockwise
		float speed = 0, noseZ = 0, steer = 0, spin = 0, dt = 0;
		//the nose's climb from which a stall turns the ride round
		float slope = kTurnSlope;
		bool grounded = false;
		bool automatic = false;
		//a grind, a flip or a manual has the board
		bool blocked = false;
	};

	struct TurnOutput {
		//rad/s about the deck's up, anticlockwise positive
		float yawRate = 0;
		bool started = false, finished = false, interrupted = false;
	};

	inline float Turned(float seconds) { return 0.5f * kPi * (1.0f - std::cos(kPi * seconds / kTurnSeconds)); }

	inline TurnOutput Advance(Turn& t, const TurnInput& in)
	{
		TurnOutput out;
		if (!std::isfinite(in.dt) || !(in.dt > 0) || !std::isfinite(in.speed) || !std::isfinite(in.noseZ) || !std::isfinite(in.steer)
			|| !std::isfinite(in.spin)) {
			out.interrupted = t.active;
			t = Turn();
			return out;
		}
		if (t.active && (!in.grounded || in.blocked)) {
			out.interrupted = true;
			t = Turn();
			return out;
		}
		if (!t.active) {
			if ((!in.automatic && std::fabs(in.steer) < 0.5f) || !in.grounded || in.blocked || !(in.noseZ >= in.slope) || in.speed > kStallSpeed || in.speed < -kRollBack) return out;
			t.active = true;
			t.time = 0;
			//an unsteered cycle follows its existing spin
			t.direction = std::fabs(in.steer) >= 0.5f ? (in.steer > 0 ? 1.0f : -1.0f) : (in.spin > 0 ? -1.0f : 1.0f);
			out.started = true;
		}
		float before = t.time;
		t.time += in.dt;
		if (t.time > kTurnSeconds) t.time = kTurnSeconds;
		//a right turn is clockwise from above
		out.yawRate = -t.direction * (Turned(t.time) - Turned(before)) / in.dt;
		if (t.time >= kTurnSeconds) {
			t = Turn();
			out.finished = true;
		}
		return out;
	}
}
