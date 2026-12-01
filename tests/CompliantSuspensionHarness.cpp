#include "dynamics/CompliantSuspension.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

struct Result {
	float peak = 0, rebound = 0, final = 0;
};

static Result Drop(float dt, float speed, int passes, bool corrected)
{
	float mass = 3249.33f / 9.81f, gravity = 98.1f, omega = 6.2831853f * 2.3f;
	float q = 0, v = speed, bump = 4.25f / 7, stroke = .5f / 7;
	float k = mass * omega * omega, sag = gravity / (omega * omega);
	float kb = 4 * mass * gravity / stroke;
	auto energy = [&]() {
		float spring = std::fmax(0.f, q + sag), buffer = std::fmax(0.f, q - bump);
		return .5f * mass * v * v + .5f * k * spring * spring + .5f * kb * buffer * buffer - mass * gravity * q;
	};
	Result result;
	for (int frame = 0; frame < int(3 / dt); ++frame) {
		float before = energy();
		v += gravity * dt;
		auto spring = CompliantSuspension::Prepare(q, mass, omega, .6f, gravity, 1, 1, dt);
		auto stop = corrected ? CompliantSuspension::Buffer(bump - q, stroke, mass, gravity, 1, dt)
							  : CompliantTravelStop::Prepare(10.f / 7 - q, 26.39f / 7, mass, gravity, dt);
		float a = 0, b = 0;
		if (!corrected) {
			float force = mass * gravity + k * std::fmin(q, 10.f / 7) + 2 * .6f * mass * omega * (v - gravity * dt);
			v -= dt * std::fmax(0.f, std::fmin(force, 4 * mass * gravity)) / mass;
		}
		for (int pass = 0; pass < passes; ++pass) {
			if (corrected) v -= CompliantTravelStop::Step(v, 1 / mass, spring, a) / mass;
			v -= CompliantTravelStop::Step(v, 1 / mass, stop, b) / mass;
		}
		q += v * dt;
		if (corrected) assert(energy() <= before + .001f * (1 + std::fabs(before)));
		result.peak = std::fmax(result.peak, q * 7);
		result.rebound = std::fmax(result.rebound, -v);
	}
	result.final = q;
	return result;
}

int main()
{
	assert(CompliantSuspension::ValidDroop(2.5f, 2.5f));
	assert(!CompliantSuspension::ValidDroop(10, 2.5f));
	assert(CompliantSuspension::Reaches(-2.5f, 2.5f));
	assert(!CompliantSuspension::Reaches(-2.6f, 2.5f));
	assert(!CompliantSuspension::Reaches(std::numeric_limits<float>::quiet_NaN(), 2.5f));
	for (float mass : {150.f, 331.2263f, 3000.f})
		for (float alignment : {.5f, .8f, 1.f})
			for (float dt : {1.f / 30, 1.f / 60, 1.f / 120}) {
				float omega = 6.2831853f * 2.3f, g = 98.1f;
				auto row = CompliantSuspension::Prepare(0, mass, omega, .6f, g, alignment, 1, dt);
				assert(row.valid);
				//a constrained corner at equilibrium transmits its weight along the normal.
				float impulse = mass * g * dt / alignment;
				assert(std::fabs(-row.allowed - row.softness * impulse) < .001f);
				assert(std::fabs(row.stiffness * alignment * alignment / (mass * omega * omega) - 1) < 1e-5f);
			}
	for (float speed : {0.f, 20.f, 40.f, 80.f, 120.f}) {
		float low = 1e6f, high = 0;
		for (float dt : {1.f / 30, 1.f / 60, 1.f / 120}) {
			auto old = Drop(dt, speed, 8, false), next = Drop(dt, speed, 8, true), converged = Drop(dt, speed, 32, true);
			assert(std::fabs(next.peak - converged.peak) < .03f);
			assert(std::fabs(next.final) < .001f);
			if (old.peak > 10) assert(next.peak < old.peak);
			low = std::fmin(low, next.peak);
			high = std::fmax(high, next.peak);
			std::printf("%.0f Hz %.0f native approach: peak %.3f -> %.3f gu, rebound %.3f -> %.3f\n", 1 / dt, speed, old.peak, next.peak, old.rebound, next.rebound);
		}
		assert(high - low < 1.5f);
	}
	assert(CompliantSuspension::ValidTravel(10, 4.75f, 4.75f, 4.25f));
	assert(!CompliantSuspension::ValidTravel(10, 10, 4.75f, 4.25f));
	for (float invalid : {0.f, -1.f, std::numeric_limits<float>::quiet_NaN()})
		assert(!CompliantSuspension::Prepare(0, invalid, 10, .6f, 98.1f, 1, 1, .016f).valid);
	std::puts("PASS: normal/axial virtual work, static weight, unilateral coupled spring/buffer energy, 8/32-pass convergence, 30/60/120 Hz landing and equilibrium");
}
