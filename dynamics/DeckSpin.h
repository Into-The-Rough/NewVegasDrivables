#pragma once

#include <cmath>

//a board spun in the air. the spin is drawn, not simulated: the board and its rider turn about the board's upright while
//the body keeps its nose to the travel, so the ride's speed, steering and camera never see it. once the board is down
//the drawing settles on the half turn the spin counted, so a half spin lands the rider riding the other way round on a
//board that keeps its travel, tail first. a spin is asked for in the air: a steer key carried up from the ground, or
//tapped, turns nothing
namespace DeckSpin {
	constexpr float kPi = 3.14159265f;
	//rad/s the board turns while a steer key is held in the air
	constexpr float kRate = 7.5f;
	//rad/s it swings on to the half turn it settles on once it is down
	constexpr float kSwingRate = 12.0f;
	//seconds off the ground before a held key spins, a hop over a bump with the steering held is not a spin
	constexpr float kArmSeconds = 0.1f;
	//seconds a key pressed in the air is held before the board turns, a tap is not a spin
	constexpr float kCommitSeconds = 0.12f;
	//radians short of a half turn that still count as one
	constexpr float kCountSlack = 0.6f;

	struct State {
		//radians the drawing is turned from the body, anticlockwise from above
		float angle = 0;
		//where it stood when the board left the ground, and the half turn it rests on or swings to
		float origin = 0, target = 0;
		float aloftTime = 0;
		bool aloft = false;
		//the key was down as the board left the ground and has not been let go since
		bool carried = false;
		//seconds the key pressed in the air has been held, and the way it turns
		float held = 0, way = 0;
	};

	struct Input {
		//the steer keys with right positive
		float steer = 0, dt = 0;
		//off the ground and not held by a rail
		bool aloft = false;
	};

	struct Output {
		float angle = 0;
		//the board came down this frame after turning this many half turns
		bool landed = false;
		unsigned halves = 0;
	};

	inline unsigned Halves(float turned)
	{
		if (!std::isfinite(turned)) return 0;
		return (unsigned)((std::fabs(turned) + kCountSlack) / kPi);
	}

	//the whole turn nearest an angle, a board halfway round goes on the way it was turning
	inline float Facing(float angle) { return std::round(angle / (2 * kPi)) * 2 * kPi; }

	//the half turn a landing settles on, the one it left from turned by the half turns the spin counted
	inline float Settle(float from, float turned) { return from + (turned < 0 ? -kPi : kPi) * (float)Halves(turned); }

	//the board rests on, or swings to, a half turn from its travel: the rider rides the other way round
	inline bool Switched(const State& s) { return std::isfinite(s.target) && std::fabs(std::remainder(s.target, 2 * kPi)) > kPi * 0.5f; }

	inline Output Advance(State& s, const Input& in)
	{
		Output out;
		if (!std::isfinite(in.dt) || !(in.dt > 0) || in.dt > 0.2f || !std::isfinite(in.steer)) {
			out.angle = s.angle;
			return out;
		}
		if (in.aloft) {
			if (!s.aloft) {
				//a swing still under way carries into the next flight as where the board stands, less whole turns
				float whole = Facing(s.target);
				s.angle -= whole;
				s.target -= whole;
				s.origin = s.angle;
				s.aloftTime = 0;
				s.aloft = true;
				s.carried = std::fabs(in.steer) >= 0.5f;
				s.held = s.way = 0;
			}
			s.aloftTime += in.dt;
			float way = std::fabs(in.steer) >= 0.5f ? (in.steer > 0 ? 1.0f : -1.0f) : 0;
			if (way == 0) {
				s.carried = false;
				s.held = 0;
			} else if (!s.carried) s.held = way == s.way ? s.held + in.dt : 0;
			s.way = way;
			if (s.aloftTime >= kArmSeconds && s.held >= kCommitSeconds) s.angle -= way * kRate * in.dt;
		} else {
			if (s.aloft) {
				s.aloft = false;
				out.landed = true;
				out.halves = Halves(s.angle - s.origin);
				s.target = Settle(s.target, s.angle - s.origin);
			}
			float left = s.target - s.angle;
			float step = kSwingRate * in.dt;
			if (std::fabs(left) <= step) {
				//whole turns are where it started
				s.angle = s.target = s.origin = std::remainder(s.target, 2 * kPi);
			} else s.angle += left > 0 ? step : -step;
		}
		out.angle = s.angle;
		return out;
	}
}
