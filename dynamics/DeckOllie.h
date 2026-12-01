#pragma once

#include <cmath>

//the board's pop: the jump key held on the ground winds the ollie up, its release fires it
namespace DeckOllie {
	//seconds of hold for the full pop
	constexpr float kChargeSeconds = 0.7f;
	//the launch speed's share at no charge and at full charge
	constexpr float kTapPop = 0.65f;
	constexpr float kFullPop = 1.3f;

	struct State {
		float charge = 0;
		bool wound = false;
	};

	struct Pop {
		bool fire = false;
		float scale = 0;
		bool flip = false;
	};

	inline float Scale(float charge)
	{
		if (!(charge > 0)) charge = 0;
		if (charge > 1.0f) charge = 1.0f;
		return kTapPop + (kFullPop - kTapPop) * charge;
	}

	//grounded is false in the air and through a rollover, a wind-up that loses the ground is dropped.
	//forward held at the release flips the board
	inline Pop Step(State& s, bool key, bool grounded, bool forward, float dt)
	{
		Pop pop;
		if (!grounded) {
			s = State();
			return pop;
		}
		if (key) {
			s.wound = true;
			if (std::isfinite(dt) && dt > 0) s.charge += dt / kChargeSeconds;
			if (s.charge > 1.0f) s.charge = 1.0f;
			return pop;
		}
		if (s.wound) {
			pop.fire = true;
			pop.scale = Scale(s.charge);
			pop.flip = forward;
		}
		s = State();
		return pop;
	}

	inline bool Winding(const State& s) { return s.wound; }
}
