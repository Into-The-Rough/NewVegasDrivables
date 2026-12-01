#include "../dynamics/WheelSurfaceFx.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>

static bool Near(float a, float b, float tolerance = 0.001f)
{
	return std::fabs(a - b) <= tolerance;
}

int main()
{
	WheelSurfaceFx::Input input;
	input.supported = true;
	input.surfaceResolved = true;
	input.referenceLoad = input.normalLoad = 3678.75f;
	input.wheelRadius = 34.5f;

	input.surface = 0;
	input.travelSpeed = 2.0f;
	auto output = WheelSurfaceFx::Resolve(input);
	assert(output.dust == 0 && output.smoke == 0);

	input.travelSpeed = 11.5f;
	output = WheelSurfaceFx::Resolve(input);
	assert(Near(output.dust, 0.675f) && output.smoke == 0);

	input.travelSpeed = 0;
	input.treadSpeed = 8.0f;
	input.slipLong = 0.5f;
	output = WheelSurfaceFx::Resolve(input);
	assert(Near(output.dust, 2.0f));

	input.surface = 1;
	output = WheelSurfaceFx::Resolve(input);
	assert(Near(output.smoke, 2.0f) && output.dust == 0);

	input.surface = 2;
	output = WheelSurfaceFx::Resolve(input);
	assert(output.smoke == 0 && output.dust == 0);
	input.surface = 3;
	output = WheelSurfaceFx::Resolve(input);
	assert(output.smoke == 0 && output.dust == 0);

	input.surface = 0;
	input.slipLong = 0;
	input.treadSpeed = 0;
	input.pulse = 1.2f;
	output = WheelSurfaceFx::Resolve(input);
	assert(Near(output.dust, 1.2f));

	input.singleTrack = true;
	output = WheelSurfaceFx::Resolve(input);
	assert(Near(output.dust, 1.2f * 0.48f));
	input.motorcycle = true;
	output = WheelSurfaceFx::Resolve(input);
	assert(Near(output.dust, 1.2f * 0.72f));

	input.singleTrack = input.motorcycle = false;
	input.normalLoad = input.referenceLoad * 0.25f;
	output = WheelSurfaceFx::Resolve(input);
	assert(Near(output.dust, 0.6f));

	input.supported = false;
	output = WheelSurfaceFx::Resolve(input);
	assert(output.smoke == 0 && output.dust == 0);
	input.supported = true;
	input.water = true;
	output = WheelSurfaceFx::Resolve(input);
	assert(output.smoke == 0 && output.dust == 0);
	input.water = false;
	input.surfaceResolved = false;
	output = WheelSurfaceFx::Resolve(input);
	assert(output.smoke == 0 && output.dust == 0);

	assert(Near(WheelSurfaceFx::TandemEmitterScale(2.0f, true, false, false), 2.0f));
	assert(WheelSurfaceFx::TandemEmitterScale(2.0f, true, false, true) == 0);
	assert(Near(WheelSurfaceFx::TandemEmitterScale(2.0f, true, true, false), 1.2f));
	assert(Near(WheelSurfaceFx::TandemEmitterScale(2.0f, true, true, true), 1.2f));

	float pulse = 0;
	WheelSurfaceFx::TriggerPulse(pulse, 1.1f);
	WheelSurfaceFx::TriggerPulse(pulse, 0.4f);
	assert(Near(pulse, 1.1f));
	WheelSurfaceFx::DecayPulse(pulse, 0.1f);
	assert(Near(pulse, 0.75f));
	WheelSurfaceFx::DecayPulse(pulse, 1.0f);
	assert(Near(pulse, 0.40f));

	for (int hz : {30, 60, 144}) {
		float buildup = 0, previous = 1.2f;
		for (int frame = 0; frame < hz * 30; ++frame) {
			float smoke = WheelSurfaceFx::AdvanceDonutSmoke(buildup, 1.2f, true, 1.0f / hz);
			assert(smoke >= previous && smoke <= 2.0f);
			if (frame == hz * 3 - 1) assert(Near(smoke, 1.59f));
			if (frame >= hz * 6) assert(Near(smoke, 1.98f));
			previous = smoke;
		}
		assert(Near(WheelSurfaceFx::AdvanceDonutSmoke(buildup, 1.8f, true, 0), 2.0f));
		for (int frame = 0; frame < hz * 2; ++frame) {
			float smoke = WheelSurfaceFx::AdvanceDonutSmoke(buildup, 1.2f, false, 1.0f / hz);
			assert(smoke <= previous && smoke >= 1.2f);
			previous = smoke;
		}
		assert(buildup == 0 && previous == 1.2f);
		assert(WheelSurfaceFx::AdvanceDonutSmoke(buildup, 1.2f, false, 1) == 1.2f);
		buildup = 1;
		//a hot tyre still respects water, airborne and non-smoking surface output
		assert(WheelSurfaceFx::AdvanceDonutSmoke(buildup, 0, true, 0.1f) == 0);
		assert(buildup < 1);
		assert(WheelSurfaceFx::AdvanceDonutSmoke(buildup, 2.4f, false, 0) == 2.4f);
		float held = buildup;
		WheelSurfaceFx::AdvanceDonutSmoke(buildup, 1, true, std::numeric_limits<float>::quiet_NaN());
		assert(buildup == held);
	}

	std::puts("wheel surface fx passed");
}
