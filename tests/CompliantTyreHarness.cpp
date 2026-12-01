#include "dynamics/CompliantSuspension.h"
#include "dynamics/CompliantTyre.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

static float Drop(float dt, float speed, int passes)
{
	const float mass = 375, gravity = 98.1f, omega = 6.2831853f * 2.3f;
	const float k = mass * omega * omega, kb = 4 * mass * gravity / (.5f / 7);
	const float bump = 4.25f / 7, damping = 2 * .6f * mass * omega;
	auto tyre = CompliantTyre::Prepare(26.39f / 7, mass * gravity, mass, dt);
	float q = 0, d = tyre.rest, velocity = speed, peak = 0, rebound = 0;
	auto energy = [&]() {
		float x = q + tyre.rest - d;
		float spring = std::fmax(0.f, x + gravity / (omega * omega));
		float buffer = std::fmax(0.f, x - bump);
		return .5f * mass * velocity * velocity + .5f * k * spring * spring
			+ .5f * kb * buffer * buffer + .5f * tyre.stiffness * d * d - mass * gravity * q;
	};
	for (int frame = 0; frame < int(4 / dt); ++frame) {
		float before = energy(), x = q + tyre.rest - d;
		auto spring = CompliantTravelStop::Spring(-x - mass * gravity / k, k, damping, dt);
		auto stop = CompliantTravelStop::Spring(bump - x, kb, 2 * std::sqrt(mass * kb), dt);
		tyre.previousSpeed = tyre.stiffness * d * dt * tyre.softness;
		velocity += gravity * dt;
		float a = 0, b = 0;
		for (int pass = 0; pass < passes; ++pass) {
			velocity -= CompliantTyre::Step(velocity, 1 / mass, spring, tyre, b, a) / mass;
			velocity -= CompliantTyre::Step(velocity, 1 / mass, stop, tyre, a, b) / mass;
		}
		d = CompliantTyre::Deflection(tyre, a + b, d, dt);
		q += velocity * dt;
		assert(std::isfinite(d) && d >= 0);
		assert(energy() <= before + .002f * (1 + std::fabs(before)));
		peak = std::fmax(peak, q);
		rebound = std::fmax(rebound, -velocity);
	}
	assert(std::fabs(q) < .002f && std::fabs(d - tyre.rest) < .002f);
	assert(rebound < speed * .3f + .001f);
	if (passes == 8) std::printf("rebound speed %.1f at %.0f Hz: %.4f native\n", speed, 1 / dt, rebound);
	return peak;
}

int main()
{
	for (float dt : {1.f / 30, 1.f / 60, 1.f / 120}) {
		for (float speed : {0.f, 20.f, 40.f, 80.f}) {
			float eight = Drop(dt, speed, 8), converged = Drop(dt, speed, 64);
			assert(std::fabs(eight - converged) < .01f);
			std::printf("series tyre %.0f Hz speed %.0f: peak %.4f, converged %.4f native\n", 1 / dt, speed, eight, converged);
		}
		//independent two-equation solution for two active rows sharing one tyre.
		auto tyre = CompliantTyre::Prepare(4, 30000, 375, dt);
		tyre.previousSpeed = tyre.stiffness * .2f * dt * tyre.softness;
		auto spring = CompliantTravelStop::Spring(-.3f, 70000, 7000, dt);
		auto buffer = CompliantTravelStop::Spring(-.1f, 2000000, 50000, dt);
		float velocity = 40, initial = velocity, inverse = 1.f / 1500, a = 0, b = 0;
		float cross = inverse + tyre.softness;
		float aa = cross + spring.softness, bb = cross + buffer.softness;
		float rhsA = initial - spring.allowed + tyre.previousSpeed;
		float rhsB = initial - buffer.allowed + tyre.previousSpeed;
		float determinant = aa * bb - cross * cross;
		float expectedA = (rhsA * bb - rhsB * cross) / determinant;
		float expectedB = (rhsB * aa - rhsA * cross) / determinant;
		assert(expectedA > 0 && expectedB > 0);
		for (int pass = 0; pass < 64; ++pass) {
			velocity -= CompliantTyre::Step(velocity, inverse, spring, tyre, b, a) * inverse;
			velocity -= CompliantTyre::Step(velocity, inverse, buffer, tyre, a, b) * inverse;
		}
		assert(std::fabs(a - expectedA) < expectedA * .001f);
		assert(std::fabs(b - expectedB) < expectedB * .001f);
	}
	std::puts("PASS: series tyre force equilibrium, total mechanical energy, rest height, unilateral load and solver convergence");
}
