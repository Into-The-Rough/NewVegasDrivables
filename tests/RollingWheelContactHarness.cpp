#include "../dynamics/RollingWheelContact.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>

static float Height(float centre, float radius, float step, bool reverse)
{
	float height = 0;
	for (uint32_t sample = 0; sample < RollingWheelContact::kSamples; ++sample) {
		float x = RollingWheelContact::Offset(sample, radius);
		float ground = (reverse ? centre + x <= 0 : centre + x >= 0) ? step : 0;
		float candidate = ground - RollingWheelContact::Rise(x, radius);
		if (candidate > height) height = candidate;
	}
	return height;
}

int main()
{
	float forward[3] = {1, 0, 0}, up[3] = {0, 0, 1};
	for (float radius : {0.30f, 0.324f, 0.336f, 0.377f}) {
		for (float step : {0.03f, 0.06f, 0.10f}) {
			float prior = 0, peak = 0;
			for (int tick = 0; tick <= 2000; ++tick) {
				float centre = -radius + 2 * radius * float(tick) / 2000;
				float actual = Height(centre, radius, step, false);
				assert(std::fabs(actual - Height(-centre, radius, step, true)) < 1e-6f);
				//exact circle against the top corner and flat surfaces of a step.
				float exact = centre >= 0 ? step : 0;
				if (centre < 0 && centre > -radius) {
					float corner = step - radius + std::sqrt(radius * radius - centre * centre);
					if (corner > exact) exact = corner;
				}
				assert(actual <= exact + 1e-5f && actual >= prior - 1e-5f);
				assert(exact - actual < radius * .17f);
				if (actual - prior > peak) peak = actual - prior;
				prior = actual;
			}
			assert(std::fabs(prior - step) < 1e-5f);
			assert(peak < step * .85f);
			std::printf("radius %.3f step %.3f: largest geometric rise %.4f (point ray %.3f)\n", radius, step, peak, step);
		}
		for (float grade : {-0.4f, 0.f, 0.4f}) {
			float length = std::sqrt(1 + grade * grade);
			float surface[3] = {-grade / length, 0, 1 / length};
			float best = -1, selected = 0;
			for (uint32_t sample = 0; sample < RollingWheelContact::kSamples; ++sample) {
				float offset = RollingWheelContact::Offset(sample, radius);
				float height = grade * offset - RollingWheelContact::Rise(offset, radius);
				if (height > best) {
					best = height;
					selected = offset;
				}
			}
			assert(std::fabs(best - radius * (length - 1)) < radius * .006f);
			float normal[3];
			RollingWheelContact::Normal(selected, radius, forward, up, surface, normal);
			for (uint32_t i = 0; i < 3; ++i) assert(std::fabs(normal[i] - surface[i]) < 1e-6f);
		}
	}
	std::puts("PASS: circle/step envelope, reverse symmetry, bounded geometric rise and planar slope normals");
}
