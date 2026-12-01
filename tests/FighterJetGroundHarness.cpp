#include "PlaneFlightSim.h"
#include <limits>

namespace {
	float roughness = 0;

	Sim::Surface Runway(Vec point)
	{
		float a = point.x * 2 * kPi / 6 + .3f * point.y;
		float b = point.x * 2.31f + 1.2f * point.y;
		float height = roughness * (std::sin(a) + .4f * std::sin(b));
		float dx = roughness * (2 * kPi / 6 * std::cos(a) + .924f * std::cos(b));
		float dy = roughness * (.3f * std::cos(a) + .48f * std::cos(b));
		Vec normal = {-dx, -dy, 1};
		return {height, Scale(normal, 1 / std::sqrt(Dot(normal, normal)))};
	}
}

int main()
{
	assert(WheelContact(0) && WheelLoad(0, 2, .4f) == 0);
	assert(!WheelContact(14.1f) && !WheelContact(-70.1f, 70));
	assert(!WheelContact(std::numeric_limits<float>::quiet_NaN()));
	assert(!WheelContact(0, std::numeric_limits<float>::quiet_NaN()));
	for (float rough : {0.0f, .04f, .08f}) {
		roughness = rough;
		for (float dt : {1.0f / 30, 1.0f / 60, 1.0f / 120}) {
			Sim sim;
			sim.spec = &PlaneSpec::kFighterJet;
			sim.arcade = true;
			sim.rate = sim.spec->ManualRate();
			sim.surface = Runway;
			unsigned transitions = 0;
			for (int i = 0; i < 8 / dt; ++i) {
				bool before = sim.s.grounded;
				sim.Step(dt, i * dt, 0, 0, true);
				if (before != sim.s.grounded) ++transitions;
			}
			std::printf("jet runway %.0f Hz, %.0f cm unevenness: %u false flight/touchdown transitions\n", 1 / dt, rough * 100, transitions);
			assert(transitions == 0);
			sim.position.z = 5;
			sim.Step(dt, 8, 0, 0, true);
			assert(!sim.s.grounded);
		}
	}
	Sim rotating;
	rotating.spec = &PlaneSpec::kFighterJet;
	rotating.velocity = {rotating.spec->rotate + 5, 0, 2};
	rotating.Step(1.0f / 60, 0, 0, 0, true);
	assert(!rotating.s.grounded);
	Sim retracted;
	retracted.spec = &PlaneSpec::kFighterJet;
	retracted.s.gear = 0;
	retracted.s.gearDown = false;
	retracted.Step(1.0f / 60, 0, 0, 0, false);
	assert(!retracted.s.grounded);
}
