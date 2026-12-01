#include "dynamics/BicycleGroundFit.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>
using namespace BicycleGroundFit;

int main()
{
	Wheel wheels[2] = {{{43.029f, 0, 24.5f}, {0, 1, 0}, 24.5f, 3.322276f, 1},
		{{-43.029f, 0, 24.5f}, {0, 1, 0}, 24.5f, 2.406855f, 1}};
	//measured gap pairs from the slope and landing log, reproduced on separate flat faces
	const float gaps[][2] = {{-11.8613f, 13.2192f}, {-1.5757f, 32.4434f},
		{4.4668f, 41.0444f}, {2.2944f, 40.9785f}, {-4.2271f, 32.0312f},
		{-7.7759f, 18.6436f}, {-9.1128f, 5.6802f}, {-14.6982f, 1.4180f},
		{-18.7363f, 1.4912f}, {-4.133f, 4.01f}, {4.01f, -4.133f}};
	for (auto& gap : gaps) {
		int queries = 0;
		auto ground = [&](float x, float, float, float& z) {
			++queries;
			z = -gap[x > 0 ? 0 : 1];
			return true;
		};
		auto fit = Resolve(wheels, 3, ground);
		assert(fit.valid && fit.pitch == 0 && fit.lift >= 0 && queries <= 78);
		for (int w = 0; w < 2; ++w) {
			auto centre = Point(wheels[w].centre, fit);
			for (int i = -1000; i <= 1000; ++i) {
				float offset = wheels[w].radius * i / 1000;
				float bottom = centre.z - std::sqrt(wheels[w].radius * wheels[w].radius - offset * offset);
				assert(bottom + gap[w] >= -0.0001f);
			}
		}
	}
	for (uint32_t support : {1u, 2u}) {
		int queries = 0;
		auto ground = [&](float x, float, float, float& z) {
			++queries;
			assert((x > 0 ? 1u : 2u) == support);
			z = 6;
			return true;
		};
		auto fit = Resolve(wheels, support, ground);
		assert(fit.valid && fit.measured == support && fit.predicted == support);
		assert(fit.pitch == 0 && std::fabs(fit.lift - 6.08f) < 0.0001f && queries <= 39);
	}
	auto absentFront = [](float x, float, float, float& z) {
		z = 6;
		return x < 0;
	};
	auto partial = Resolve(wheels, 3, absentFront);
	assert(partial.valid && partial.measured == 2 && partial.pitch == 0 && partial.after[1] > 0);
	auto absent = [](float, float, float, float&) {
		return false;
	};
	assert(!Resolve(wheels, 3, absent).valid);
	assert(!Resolve(wheels, 0, absent).valid);
	auto tooDeep = [](float, float, float, float& z) {
		z = 80;
		return true;
	};
	auto limited = Resolve(wheels, 3, tooDeep);
	assert(limited.valid && limited.status == Fit::Status::Limited && limited.lift == 45);
	assert(limited.pitch == 0 && limited.after[0] < 0);
	std::mt19937 random(527);
	std::uniform_real_distribution<float> height(-3, 8);
	for (int i = 0; i < 10000; ++i) {
		float f = height(random), r = height(random);
		auto ground = [&](float x, float, float, float& z) {
			z = x > 0 ? f : r;
			return true;
		};
		auto normal = Solve(wheels, ground);
		auto guarded = Resolve(wheels, 3, ground);
		assert(normal.valid && guarded.valid);
		assert(normal.pitch == guarded.pitch && normal.lift == guarded.lift);
		assert(!std::memcmp(normal.after, guarded.after, sizeof(normal.after)));
	}
	auto flat = [](float, float, float, float& z) {
		z = 0;
		return true;
	};
	auto settled = Resolve(wheels, 3, flat);
	assert(settled.valid && settled.pitch == 0 && settled.lift == 0);
	std::puts("PASS bicycle landing: recorded gap pairs, dense tyre clearance, either single contact, missing probe, bounded deep contact, unchanged normal fits, no resting lift");
}
