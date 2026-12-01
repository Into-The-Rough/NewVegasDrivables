#include "../drivables/CompanionParachutePolicy.h"
#include <cassert>
#include <cstdio>

int main()
{
	using namespace CompanionParachutePolicy;
	assert(!FlightAllowed(false, false, false)); //15 m crash fall without player deployment
	assert(FlightAllowed(false, true, false)); //high aircraft bailout after player deployment
	assert(FlightAllowed(true, false, false)); //companions keep gliding after the player lands first
	assert(!FlightAllowed(true, false, true)); //player cut away releases open companion canopies
	assert(FlightAllowed(false, true, true)); //player redeploys while cut away flag still set
	puts("PASS companion deployment follows the player's canopy and releases on cutaway");
	for (unsigned i = 0; i < kCapacity; ++i) {
		auto a = Formation(i, 0);
		assert(std::isfinite(a.x) && a.y <= -280.0f);
		for (unsigned j = 0; j < i; ++j) {
			auto b = Formation(j, 0);
			assert(std::hypot(a.x - b.x, a.y - b.y) >= 250.0f);
		}
		auto turned = Formation(i, 1.57079632679f);
		assert(std::fabs(turned.x - a.y) < .01f && std::fabs(turned.y + a.x) < .01f);
	}
	assert(Sink(0, 3.5f) == 3.5f && Sink(0, 8) == 8);
	assert(Sink(-100, 8) == 3.5f && Sink(100, 0) == 8);
	for (float fps : {30.0f, 60.0f, 144.0f}) {
		ParachutePolicy::HorizontalVelocity v;
		float x = -50, y = -40;
		for (int frame = 0; frame < int(fps * 20); ++frame) {
			v = Follow(v, -x, -y, 0, 0, 1 / fps);
			x += v.x / fps; y += v.y / fps;
			assert(std::hypot(v.x, v.y) <= kCatchupSpeed + .001f);
		}
		assert(std::hypot(x, y) < .05f);
	}
	auto stopped = Follow({1, 2}, 10, 10, 0, 0, 0);
	assert(stopped.x == 1 && stopped.y == 2);
	puts("PASS companion formation separation, rotation, sink limits, catch-up convergence and frame rates");
}
