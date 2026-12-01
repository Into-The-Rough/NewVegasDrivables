#include "../drivables/RoadInstrumentPolicy.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace Drivables::RoadInstrumentPolicy;

int main()
{
	unsigned count = 0;
	for (const auto& rig : kRigs) {
		for (unsigned i = 0; i < kMaxDials; ++i) {
			const auto& dial = rig.dials[i];
			if (!dial.node) continue;
			++count;
			assert(dial.maximum > 0 && dial.reading <= kThrottle && dial.markCount <= 16);
			for (unsigned j = 1; j < dial.markCount; ++j) {
				assert(dial.marks[j].value > dial.marks[j-1].value);
				assert(dial.marks[j].angle > dial.marks[j-1].angle);
			}
			const unsigned samples = dial.markCount ? dial.markCount : 7;
			for (unsigned j = 0; j < samples; ++j) {
				const float value = dial.markCount ? dial.marks[j].value : dial.maximum*j/6;
				float input[5] = {};
				input[dial.reading] = dial.reading == kSpeed
					? value*70/(dial.units == DashboardPolicy::kKmh ? 3.6f : 2.23693629f) : value;
				const auto read = Read(rig, input[0], input[1], input[2], input[3], input[4]);
				assert(read.visible[i]);
				const float expected = dial.markCount ? dial.marks[j].angle : dial.start+dial.sweep*j/6;
				assert(std::fabs(read.angle[i]-expected*.01745329252f) < .00001f);
				assert(std::fabs(Read(rig, -input[0], input[1], input[2], input[3], input[4]).angle[i]-read.angle[i]) < .00001f);
				std::printf("%s %u %.7f %.9f\n", rig.label, i, value, read.angle[i]);
			}
			float input[5] = { 70, 1200, .5f, .75f, .3f };
			input[dial.reading] = std::numeric_limits<float>::quiet_NaN();
			const auto bad = Read(rig, input[0], input[1], input[2], input[3], input[4]);
			for (unsigned j = 0; j < kMaxDials; ++j)
				if (rig.dials[j].node) assert(bad.visible[j] == (rig.dials[j].reading != dial.reading));
			const float low = dial.markCount ? dial.marks[0].angle : dial.start;
			const float high = dial.markCount ? dial.marks[dial.markCount-1].angle : dial.start+dial.sweep;
			assert(std::fabs(CalibratedAngle(dial, -100)-low*.01745329252f) < .00001f);
			assert(std::fabs(CalibratedAngle(dial, dial.maximum*2)-high*.01745329252f) < .00001f);
		}
	}
	assert(count >= sizeof(kRigs) / sizeof(kRigs[0]));
}
