#include "dynamics/CompliantTravelStop.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>

struct Impact {
	float compression = 0;
	float rebound = 0;
};

static Impact Drop(bool buffered, float dt, float initial)
{
	float mass = 120, gravity = 98.1f, position = 0, velocity = initial;
	float omega = 6.2831853f * 1.8f;
	Impact result;
	for (int frame = 0; frame < int(2 / dt); ++frame) {
		float force = mass * gravity + mass * omega * omega * position + 2 * .85f * mass * omega * velocity;
		force = std::fmax(0.f, std::fmin(force, 4 * mass * gravity));
		velocity += (gravity - force / mass) * dt;
		auto row = buffered
			? CompliantTravelStop::PrepareBuffer(2.f / 7 - position, 4.f / 7, mass, gravity, dt)
			: CompliantTravelStop::Prepare(7.5f / 7 - position, 21.4f / 7, mass, gravity, dt);
		float accumulated = 0;
		velocity -= CompliantTravelStop::Step(velocity, 1 / mass, row, accumulated) / mass;
		position += velocity * dt;
		result.compression = std::fmax(result.compression, position * 7);
		result.rebound = std::fmax(result.rebound, -velocity);
	}
	return result;
}

int main()
{
	using namespace CompliantTravelStop;
	for (float dt : {1.f / 30, 1.f / 60, 1.f / 144}) {
		auto row = PrepareBuffer(0, 4.f / 7, 120, 98.1f, dt);
		assert(row.valid);
		assert(std::fabs(row.stiffness * (4.f / 7) / (120 * 98.1f) - 4) < 1e-5f);
		assert(std::fabs(row.damping / (2 * std::sqrt(120 * row.stiffness)) - 1) < 1e-5f);
		float impulse = 0;
		assert(Step(0, 1.f / 120, PrepareBuffer(2.f / 7, 4.f / 7, 120, 98.1f, dt), impulse) == 0);
		for (float speed : {20.f, 30.f, 40.f}) {
			auto old = Drop(false, dt, speed), next = Drop(true, dt, speed);
			assert(next.compression < old.compression && next.rebound < old.rebound);
			std::printf("axle drop %.0f Hz, native speed %.0f: compression %.2f -> %.2f gu, rebound %.2f -> %.2f\n",
				1 / dt, speed, old.compression, next.compression, old.rebound, next.rebound);
		}
	}
	for (float mass : {150.f, 420.f, 3000.f})
		for (float radius : {2.f, 3.36f, 8.f})
			for (float dt : {1.f / 30, 1.f / 60, 1.f / 144}) {
				auto row = Prepare(0, radius, mass, 98.1f, dt);
				assert(row.valid);
				float sag = radius * kStaticDeflectionShare;
				assert(std::fabs(row.stiffness * sag / (mass * 98.1f) - 1) < 1e-5f);
				for (float gap : {-.4f, 0.f, .4f})
					for (float initial : {-30.f, 0.f, 30.f, 150.f}) {
						row = Prepare(gap, radius, mass, 98.1f, dt);
						float speed = initial, sum = 0;
						float first = Step(speed, 1 / mass, row, sum);
						speed -= first / mass;
						for (int pass = 1; pass < 32; ++pass) speed -= Step(speed, 1 / mass, row, sum) / mass;
						assert(std::fabs(sum - first) < .002f * (1 + first));
						assert(sum >= 0 && std::isfinite(speed));
						if (gap > 0 && initial <= gap / dt) assert(sum == 0);
						if (gap <= 0 && sum > 0) {
							float nextGap = gap - speed * dt;
							float force = -row.stiffness * nextGap + row.damping * speed;
							assert(std::fabs(force * dt - sum) < .002f * (1 + sum));
							float before = .5f * mass * initial * initial + .5f * row.stiffness * gap * gap;
							float compression = std::fmin(nextGap, 0.f);
							float after = .5f * mass * speed * speed + .5f * row.stiffness * compression * compression;
							assert(after <= before * 1.00001f + .01f);
						}
					}
				//sustained loading converges to force/k, including six-gravity track loading
				for (float load : {1.f, 6.f}) {
					float gap = 0, speed = 0;
					for (int step = 0; step < int(4 / dt); ++step) {
						speed += 98.1f * load * dt;
						row = Prepare(gap, radius, mass, 98.1f, dt);
						float sum = 0;
						speed -= Step(speed, 1 / mass, row, sum) / mass;
						gap -= speed * dt;
					}
					assert(std::fabs(gap + load * sag) < .002f && std::fabs(speed) < .002f);
				}
			}

	struct Recorded {
		float mass, radius, dt, gap, approach, oldAllowed, oldImpulse;
	};

	for (const auto& f : {Recorded{150, 23.5f / 6.999125481f, .01385f, 1.06917f, 112.2741f, 75.9014f, 5918.77441f},
			 Recorded{4108.17f / 9.81f, 26.39f / 6.999125481f, .01387f, .51534f, 97.6967f, 23.7378f, 59707.45703f}}) {
		auto row = Prepare(f.gap, f.radius, f.mass, 98.1f, f.dt);
		float inverse = (f.approach - f.oldAllowed) / f.oldImpulse, sum = 0;
		float impulse = Step(f.approach, inverse, row, sum);
		assert(impulse > 0 && impulse < f.oldImpulse);
		assert(f.approach - impulse * inverse > 0);
		std::printf("recorded %.0f kg corner: stop impulse %.1f -> %.1f (single-row replay, not a vehicle simulation)\n", f.mass, f.oldImpulse, impulse);
	}
	for (float invalid : {0.f, -1.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
		assert(!Prepare(0, invalid, 150, 98.1f, .016f).valid);
		assert(!Prepare(0, 3, invalid, 98.1f, .016f).valid);
		assert(!Prepare(0, 3, 150, 98.1f, invalid).valid);
	}
	std::puts("PASS: implicit force law, unilateral release, iteration invariance, mechanical energy, mass/radius scaling, 30/60/144 fps equilibrium and recorded impacts");
}
