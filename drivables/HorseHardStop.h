#pragma once
#include <cmath>

namespace HorseHardStop {
	struct State {
		float pose = 0;
		float stopped = 0;
		bool requested = false;
		bool armed = false;
		bool active = false;

		bool Step(bool allowed, float speed, float canter, float demand, float steer, float dt)
		{
			if (!allowed || !std::isfinite(dt) || dt <= 0 || dt > .1f || !std::isfinite(speed)) {
				*this = {};
				return false;
			}
			bool down = demand >= .2f;
			if (down && !requested) armed = canter > 0 && speed >= canter;
			requested = down;
			if (!down) {
				armed = active = false;
				stopped = 0;
			} else if (armed && demand >= .9f && speed > .5f) {
				active = true;
				armed = false;
			}
			if (active && speed <= .5f) stopped += dt;
			bool loading = active && stopped < .12f;
			pose += ((loading ? 1.f : 0.f) - pose) * -std::expm1(-dt / (loading ? .10f : .18f));
			if (!loading && pose < .001f) pose = 0;
			bool plant = active && (stopped < .12f || std::fabs(steer) > .20f);
			if (!plant && active) active = false;
			return plant;
		}
	};
}
