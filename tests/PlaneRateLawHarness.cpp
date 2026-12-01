#include "PlaneFlightSim.h"
#include <cmath>

//the stunt biplane flown by hand at height, full power
static Sim Airborne(float speed, bool rate)
{
	Sim sim;
	sim.spec = &PlaneSpec::kBiplane;
	sim.position.z = 600;
	sim.velocity = {speed, 0, 0};
	sim.s.grounded = false;
	sim.s.spool = 1;
	sim.s.throttle = 1;
	sim.s.gearDown = false;
	sim.s.gear = 0;
	sim.rate = rate;
	return sim;
}

static float Bank(const Sim& sim) { return std::atan2(sim.l.z, sim.u.z); }

int main()
{
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	constexpr float dt = 1.0f / 60;
	float fastRoll = 0;
	{
		//full stick rolls the biplane all the way round, the attitude law never gets past 0.9 rad
		Sim sim = Airborne(55, true);
		float turned = 0, last = Bank(sim), full = -1, start = sim.position.z;
		for (int i = 0; i < 600 && full < 0; i++) {
			sim.Step(dt, i * dt, 0, 1, true);
			float bank = Bank(sim);
			turned += std::remainder(bank - last, 2 * kPi);
			last = bank;
			if (std::fabs(turned) >= 2 * kPi) full = i * dt;
		}
		std::printf("full roll %.2fs height lost %.1f m\n", full, start - sim.position.z);
		assert(full > 1.0f && full < 2.5f && start - sim.position.z < 8);
		fastRoll = full;
		Sim attitude = Airborne(55, false);
		for (int i = 0; i < 600; i++) attitude.Step(dt, i * dt, 0, 1, true);
		assert(std::fabs(Bank(attitude)) < 1.0f);
	}
	{
		//slow, the same stick rolls lazily, fast it rolls crisply
		Sim slow = Airborne(30, true);
		float turned = 0, last = Bank(slow);
		int i = 0;
		for (; i < 900 && std::fabs(turned) < 2 * kPi; i++) {
			slow.Step(dt, i * dt, 0, 1, true);
			float bank = Bank(slow);
			turned += std::remainder(bank - last, 2 * kPi);
			last = bank;
		}
		std::printf("full roll at 30 m/s %.2fs\n", i * dt);
		assert(i * dt > fastRoll * 1.3f && i * dt < 4.5f);
	}
	{
		//let go at 60 degrees: the roll stops within a quarter turn and the wings stay there
		Sim sim = Airborne(55, true);
		int i = 0;
		for (; i < 600 && Bank(sim) < 1.05f; i++) sim.Step(dt, i * dt, 0, 1, true);
		float released = Bank(sim);
		for (int k = 0; k < 40; k++, i++) sim.Step(dt, i * dt, 0, 0, true);
		float stopped = Bank(sim);
		for (int k = 0; k < 80; k++, i++) sim.Step(dt, i * dt, 0, 0, true);
		std::printf("bank released %.2f stopped %.2f after 2s %.2f\n", released, stopped, Bank(sim));
		assert(stopped - released < .35f && std::fabs(Bank(sim) - stopped) < .05f);
	}
	{
		//held back stick at speed carries the nose over the top and back to level
		Sim sim = Airborne(65, true);
		bool inverted = false, around = false;
		float low = sim.position.z, took = 0;
		for (int i = 0; i < 1500 && !around; i++) {
			sim.Step(dt, i * dt, 1, 0, true);
			if (sim.u.z < -.5f) inverted = true;
			if (inverted && sim.u.z > .9f && sim.f.z > -.2f && sim.f.z < .3f) { around = true; took = i * dt; }
			if (sim.position.z < low) low = sim.position.z;
		}
		std::printf("loop inverted %d around %d in %.1fs lowest %.0f m\n", inverted, around, took, low);
		assert(inverted && around && took < 11 && low > 300);
	}
	{
		//inverted and hands off, the nose slowly falls away from the sky
		Sim sim = Airborne(55, true);
		int i = 0;
		for (; i < 600 && std::fabs(Bank(sim)) < 3.0f; i++) sim.Step(dt, i * dt, 0, 1, true);
		float nose = std::asin(Clamp(sim.f.z, -1, 1)), height = sim.position.z;
		for (int k = 0; k < 180; k++, i++) sim.Step(dt, i * dt, 0, 0, true);
		float later = std::asin(Clamp(sim.f.z, -1, 1));
		std::printf("inverted nose %.2f after 3s %.2f height lost %.1f m\n", nose, later, height - sim.position.z);
		assert(later < nose - .05f && height - sim.position.z < 40);
		Sim held = Airborne(55, true);
		int j = 0;
		for (; j < 600 && std::fabs(Bank(held)) < 3.0f; j++) held.Step(dt, j * dt, 0, 1, true);
		float top = held.position.z;
		for (int k = 0; k < 180; k++, j++) held.Step(dt, j * dt, -.3f, 0, true);
		std::printf("inverted with a little push: height change %.1f m\n", held.position.z - top);
		assert(held.position.z - top > -10);
	}
	{
		//the landing helper steadies a hands-off approach and gives way to any input
		Sim sim = Airborne(30, true);
		Input in;
		in.velocity = {30, 0, -1};
		in.rate = true;
		in.mass = sim.spec->mass;
		in.bank = .2f;
		PlaneArcade::Approach help;
		help.steady = 1;
		Output out = Evaluate(*sim.spec, sim.s, in);
		Output steadied = out;
		PlaneArcade::Stabilize(*sim.spec, help, in, steadied);
		assert(std::fabs(steadied.angularAcceleration.x - out.angularAcceleration.x) > 1e-4f);
		in.roll = .3f;
		out = Evaluate(*sim.spec, sim.s, in);
		Output flown = out;
		PlaneArcade::Stabilize(*sim.spec, help, in, flown);
		assert(flown.angularAcceleration.x == out.angularAcceleration.x
			&& flown.angularAcceleration.y == out.angularAcceleration.y);
	}
	{
		//cruise steers the rate-law plane with the attitude law it was built for
		Sim sim = Airborne(55, true);
		Input in;
		in.velocity = {55, 0, 0};
		in.mass = sim.spec->mass;
		in.roll = .5f;
		Output attitude = Evaluate(*sim.spec, sim.s, in);
		in.rate = true;
		Output rate = Evaluate(*sim.spec, sim.s, in);
		assert(attitude.angularAcceleration.x != rate.angularAcceleration.x);
		Input heavy = in;
		Output b29 = Evaluate(PlaneSpec::kB29, sim.s, heavy);
		heavy.rate = false;
		Output b29Attitude = Evaluate(PlaneSpec::kB29, sim.s, heavy);
		assert(b29.angularAcceleration.x == b29Attitude.angularAcceleration.x);
	}
	{
		//held back stick lifts the biplane clear before its first loop
		Sim sim;
		sim.spec = &PlaneSpec::kBiplane;
		sim.rate = sim.spec->ManualRate();
		sim.s.spool = 1;
		float worst = 0;
		bool climbing = false;
		for (int i = 0; i < 2400 && !climbing; i++) {
			float t = i * dt;
			bool rotating = sim.Local(sim.velocity).x > sim.spec->rotate;
			sim.Step(dt, t, rotating ? 1.0f : 0, 0, true);
			Vec local = sim.Local(sim.velocity);
			if (!sim.s.grounded && local.x > 5) worst = std::fmax(worst, std::atan2(-local.z, std::fabs(local.x)));
			if (sim.position.z > 40 && sim.velocity.z > 1) climbing = true;
		}
		std::printf("held pull takeoff: worst alpha %.3f climbing %d height %.0f m\n", worst, climbing, sim.position.z);
		assert(climbing && worst < .30f);
	}
	{
		Pilot pilot;
		Mouse(pilot, 0, .6f, false, dt, true);
		float pulled = pilot.pitch;
		for (int i = 0; i < 120; i++) Mouse(pilot, 0, 0, false, dt, true);
		assert(pulled > .5f && pilot.pitch < .1f);
		Pilot held;
		Mouse(held, 0, .6f / kMouseGain, false, dt);
		for (int i = 0; i < 120; i++) Mouse(held, 0, 0, false, dt);
		assert(held.pitch == pulled);
	}
	std::puts("PASS rate law: full rolls, bank holds on release, loops at speed, inverted nose falls, hands-off landing help, cruise and B-29 keep the attitude law, mouse pitch springs back");
	return 0;
}
