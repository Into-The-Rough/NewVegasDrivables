#include "PlaneFlightSim.h"

int main()
{
	for (const auto* spec : PlaneSpec::kAll) {
		bool stunt = spec == &PlaneSpec::kBiplane;
		assert(spec->ManualRate() == stunt && spec->stunts == stunt);
		for (float dt : {1.0f / 30, 1.0f / 60, 1.0f / 120}) {
			Sim sim;
			sim.spec = spec;
			sim.rate = spec->ManualRate();
			sim.position.z = 600;
			sim.velocity = {80, 0, 0};
			sim.s.grounded = false;
			sim.s.spool = sim.s.throttle = 1;
			sim.s.gearDown = spec->fixedGear;
			sim.s.gear = spec->fixedGear ? 1 : 0;
			bool inverted = false;
			float bank = 0;
			for (int i = 0; i < int(8 / dt); ++i) {
				sim.Step(dt, i * dt, 0, 1, true);
				bank = std::atan2(sim.l.z, sim.u.z);
				inverted = inverted || sim.u.z < 0;
				if (!stunt) assert(std::fabs(bank) < 1.1f);
			}
			assert(inverted == stunt);
			if (!stunt) {
				assert(bank > .6f);
				for (int i = 0; i < int(10 / dt); ++i) sim.Step(dt, 8 + i * dt, 0, 0, true);
				bank = std::atan2(sim.l.z, sim.u.z);
				assert(std::fabs(bank) < .05f && std::fabs(sim.omega.x) < .02f);
			}
			Pilot pilot;
			Mouse(pilot, .2f, .2f, false, dt, sim.rate);
			float pitch = pilot.pitch;
			for (int i = 0; i < int(3 / dt); ++i) Mouse(pilot, 0, 0, false, dt, sim.rate);
			assert(stunt ? pilot.pitch < .01f : pilot.pitch == pitch);
			assert(std::fabs(pilot.turn) < .01f);
			std::printf("aircraft %06X %.0f Hz: %s, release bank %.3f\n", spec->profile, 1 / dt,
				stunt ? "full rolls" : "bounded bank and wings level on release", bank);
		}
	}
}
