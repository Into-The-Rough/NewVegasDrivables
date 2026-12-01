#include "../drivables/DeSotoInstrumentPolicy.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <initializer_list>

using namespace Drivables::DeSotoInstrumentPolicy;

int main()
{
	//fixed mph faces still use the hud conversion when its selected units are km/h
	for (int mph = 0; mph <= 120; mph += 20) {
		const float speed = mph * 70.0f / 2.23693629f;
		const auto needles = Read(speed, 0, 0);
		assert(std::fabs(DashboardPolicy::DisplaySpeed(speed, DashboardPolicy::kKmh) - mph*1.609344f) < .0001f);
		assert(std::fabs(needles.angle[kSpeed] - (-135 + mph*2.25f)*.01745329252f) < .00001f);
		assert(Read(-speed, 0, 0).angle[kSpeed] == needles.angle[kSpeed]);
		std::printf("0 %d %.9f %.6f\n", mph, needles.angle[kSpeed], -135+mph*2.25f);
	}
	for (int rpm = 0; rpm <= 9000; rpm += 3000) {
		const auto needles = Read(0, float(rpm), 0);
		assert(std::fabs(needles.angle[kRpm] - (-135+rpm*.03f)*.01745329252f) < .00001f);
		std::printf("1 %d %.9f %.6f\n", rpm, needles.angle[kRpm], -135+rpm*.03f);
	}
	for (float fuel : {0.0f, .5f, 1.0f}) {
		const auto needles = Read(0, 0, fuel);
		assert(std::fabs(needles.angle[kFuel] - (-135+270*fuel)*.01745329252f) < .00001f);
		std::printf("2 %.1f %.9f %.6f\n", fuel, needles.angle[kFuel], -135+270*fuel);
	}
	const auto low = Read(0, -100, -1), high = Read(100000, 10000, 2);
	for (unsigned i = 0; i < kCount; ++i) {
		assert(low.visible[i] && high.visible[i]);
		assert(low.angle[i] == Angle(0) && high.angle[i] == Angle(1));
	}
	const float bad = std::numeric_limits<float>::quiet_NaN();
	assert(!Read(bad, 0, 0).visible[kSpeed]);
	assert(!Read(0, bad, 0).visible[kRpm]);
	assert(!Read(0, 0, bad).visible[kFuel]);
	assert(Read(bad, 0, 0).visible[kFuel]);
	for (bool visible : Read(INFINITY, INFINITY, INFINITY).visible) assert(!visible);
	const auto idle = Read(0, 700, .25f), revving = Read(0, 3000, .25f);
	assert(idle.angle[kSpeed] == revving.angle[kSpeed]);
	assert(idle.angle[kRpm] < revving.angle[kRpm]);
	assert(idle.angle[kFuel] == revving.angle[kFuel]);
}
