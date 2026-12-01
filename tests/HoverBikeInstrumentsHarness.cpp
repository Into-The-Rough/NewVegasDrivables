#include "../drivables/RoadInstrumentPolicy.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <string_view>
using namespace Drivables::RoadInstrumentPolicy;

int main()
{
	const Rig* hover = nullptr;
	for (const auto& rig : kRigs)
		if (std::string_view(rig.label) == "hoverbike") hover = &rig;
	assert(hover);
	for (int mph = 0; mph <= 100; mph += 20) {
		const float speed = mph / 2.23693629f * 70;
		const auto needles = Read(*hover, speed, 5000, 0, mph*.01f, 1);
		for (unsigned i = 0; i < 2; ++i) {
			assert(needles.visible[i]);
			assert(std::fabs(needles.angle[i]-(-135+mph*2.7f)*.01745329252f)<.000001f);
			std::printf("%u %d %.9f\n", i, mph, needles.angle[i]);
		}
		assert(Read(*hover, -speed, 0, 1, mph*.01f, 0).angle[0] == needles.angle[0]);
	}
	const float nan = std::numeric_limits<float>::quiet_NaN();
	assert(!Read(*hover, nan, 0, 1, 1, 0).visible[0]);
	assert(Read(*hover, nan, 0, 1, 1, 0).visible[1]);
	assert(!Read(*hover, 0, 0, 1, nan, 0).visible[1]);
	assert(Read(*hover, 99999, 0, 1, 2, 0).angle[0] == Angle(1));
	assert(Read(*hover, 0, 0, 1, -1, 0).angle[1] == Angle(0));
}
