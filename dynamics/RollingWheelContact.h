#pragma once

#include <cmath>
#include <cstdint>

namespace RollingWheelContact {
	constexpr uint32_t kSamples = 9;
	constexpr float kSampleSpacing = 0.2f;
	constexpr float kFaceTolerance = 0.101f;
	constexpr uint32_t kRefinementPasses = 6;
	constexpr float kRefinedFaceTolerance = kSampleSpacing / (1u << (kRefinementPasses + 1)) + 0.0001f;

	struct Sample {
		float offset = 0;
		float compression = 0;
		float point[3] = {};
		float normal[3] = {};
	};

	inline float Offset(uint32_t sample, float radius)
	{
		if (!sample) return 0;
		float fraction = float((sample + 1) / 2) * kSampleSpacing;
		return radius * ((sample & 1) ? fraction : -fraction);
	}

	inline float Rise(float offset, float radius)
	{
		return radius - std::sqrt(radius * radius - offset * offset);
	}

	inline float Tangent(float radius, const float forward[3], const float up[3], const float surface[3])
	{
		float nf = 0, nu = 0;
		for (uint32_t i = 0; i < 3; ++i) {
			nf += surface[i] * forward[i];
			nu += surface[i] * up[i];
		}
		float length = std::sqrt(nf * nf + nu * nu);
		return length > 0 ? -radius * nf / length : 0;
	}

	inline float Potential(const Sample& sample, float radius, const float forward[3], const float up[3])
	{
		float nf = 0, nu = 0;
		for (uint32_t i = 0; i < 3; ++i) {
			nf += sample.normal[i] * forward[i];
			nu += sample.normal[i] * up[i];
		}
		if (nu < 0.5f) return sample.compression;
		float tangent = Tangent(radius, forward, up, sample.normal);
		//choose a search seed only; an extrapolated face never supplies contact.
		return sample.compression + Rise(sample.offset, radius) - Rise(tangent, radius)
			- nf / nu * (tangent - sample.offset);
	}

	template<typename Probe>
	void Refine(float radius, Sample& best, Probe probe)
	{
		float spacing = radius * kSampleSpacing;
		float extent = radius * kSampleSpacing * ((kSamples - 1) / 2);
		for (uint32_t pass = 0; pass < kRefinementPasses; ++pass) {
			spacing *= 0.5f;
			float centre = best.offset;
			for (int side = -1; side <= 1; side += 2) {
				float offset = centre + side * spacing;
				if (std::fabs(offset) > extent) continue;
				Sample candidate;
				if (probe(offset, candidate) && candidate.compression > best.compression) best = candidate;
			}
		}
	}

	inline void Normal(float offset, float radius, const float forward[3],
		const float up[3], const float surface[3], float out[3], float tolerance = kFaceTolerance)
	{
		float tangent = Tangent(radius, forward, up, surface);
		//on a face keep its normal; at a road edge use the tyre's radial contact normal.
		if (std::fabs(offset - tangent) <= radius * tolerance) {
			for (uint32_t i = 0; i < 3; ++i) out[i] = surface[i];
			return;
		}
		float vertical = std::sqrt(radius * radius - offset * offset) / radius;
		for (uint32_t i = 0; i < 3; ++i)
			out[i] = up[i] * vertical - forward[i] * (offset / radius);
	}
}
