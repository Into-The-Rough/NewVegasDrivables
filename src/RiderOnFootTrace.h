#pragma once

class Actor;

namespace Drivables::RiderOnFootTrace {
	struct State {
		bool ridden = false;
		float remaining = 0, poll = 0;
	};

	void Update(State& state, Actor* actor, unsigned vehicle, bool riding, bool fighting, float dt);
}
