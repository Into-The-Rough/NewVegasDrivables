#include "../dynamics/MotorcycleDrama.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace MotorcycleDrama;
static unsigned Run(State& s, Input& in, float seconds)
{
	unsigned shots = 0;
	for (int n = 0; n < int(seconds / in.dt + .5f); ++n) {
		auto out = Step(s, in);
		if (out.shot) ++shots;
		assert(out.shot >= 0 && out.shot <= 1 && out.flame >= 0 && out.flame <= 1);
		assert(s.work >= 0 && s.work <= 1);
	}
	return shots;
}
int main()
{
	for (float hz : {30.f, 60.f, 144.f}) {
		Input in; in.dt = 1 / hz; in.active = true; in.rpm = .8f; in.speed = 20;
		State s;
		assert(Run(s, in, 5) == 0 && s.work == 0);
		in.throttle = 1;
		assert(Run(s, in, .2f) == 0);
		in.throttle = 0;
		assert(Run(s, in, 1) == 0);
		s = {}; in.throttle = 1;
		assert(Run(s, in, 1) == 0);
		in.throttle = 0;
		assert(Run(s, in, 1) == 1);
		s = {}; in.throttle = 1;
		assert(Run(s, in, 5) == 0);
		in.throttle = 0;
		unsigned burst = Run(s, in, 1);
		assert(burst >= 2 && burst <= 3);
		assert(Run(s, in, 12) == 0 && s.work < .001f);
		//a fast analogue release crosses several frames instead of one digital edge
		s = {}; in.throttle = 1; Run(s, in, 2);
		unsigned analogue = 0;
		for (int n = 0; n < int(hz * .2f); ++n) {
			in.throttle = 1 - (n + 1) / (hz * .2f);
			if (Step(s, in).shot) ++analogue;
		}
		in.throttle = 0; analogue += Run(s, in, 1);
		assert(analogue == 1);
		//idle revving and steering changes alone do not qualify as road load
		s = {}; in.speed = 0; in.throttle = 1;
		Run(s, in, 5); in.throttle = 0;
		assert(Run(s, in, 1) == 0);
		s = {}; in.throttle = 1; in.burnout = true; in.handbrake = 1;
		Run(s, in, 2); in.burnout = false;
		assert(!Step(s, in).shot);
		in.burnout = true; Run(s, in, 2);
		in.burnout = false; in.handbrake = 0;
		auto release = Step(s, in); assert(release.release && release.shot > .9f);
		in.active = false; assert(!Step(s, in).shot && s.work == 0 && s.flash == 0);
		in.active = true; in.throttle = 0; in.speed = 20;
		assert(Run(s, in, 1) == 0);
		in.dt = NAN; assert(!Step(s, in).shot);
	}
	assert(Scrape(0, 1, 15, true, true) > .5f);
	assert(Scrape(.5f, .8f, 15, true, true) > 0);
	for (float gap : {-10.f, 2.f, 10.f, NAN}) assert(Scrape(gap, 1, 15, true, true) == 0);
	assert(Scrape(0, .4f, 15, true, true) == 0);
	assert(Scrape(0, 1, 1, true, true) == 0);
	assert(Scrape(0, 1, 15, false, true) == 0);
	assert(Scrape(0, 1, 15, true, false) == 0);
	std::puts("PASS motorcycle drama: loaded lift-off, analogue release, bounded bursts, burnout release, reset and measured scrape gates at 30/60/144 Hz");
}
