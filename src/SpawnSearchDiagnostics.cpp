#include "SpawnSearchDiagnostics.h"
#include "../drivables/Log.h"
#include <new>

namespace Drivables::SpawnSearchDiagnostics {

	Search::Search(uint32_t base)
	{
#if DRIVABLES_BUILD_MODE == 0
		base_ = base;
		if (base) candidates_.reset(new (std::nothrow) Candidate[kCapacity]);
#else
		(void)base;
#endif
	}

	Candidate* Search::Next(int32_t ring, int32_t spoke, float x, float y)
	{
		if (!Enabled()) return nullptr;
		if (count_ == kCapacity) {
			++omitted_;
			return nullptr;
		}
		auto& candidate = candidates_[count_++];
		candidate.ring = ring;
		candidate.spoke = spoke;
		candidate.x = x;
		candidate.y = y;
		return &candidate;
	}

	Search::~Search()
	{
		if (!base_) return;
		Log("spawn search: base %08X anchor %08X cell %08X world %08X filter %08X centre %.6f/%.6f/%.6f avoid %.6f/%.6f/%.6f heading %.9f radius %.6f search %.6f avoidRadius %.6f searched %.6f",
			base_, input.anchor, input.cell, input.world, input.filter,
			input.centre.x, input.centre.y, input.centre.z, input.avoid.x, input.avoid.y, input.avoid.z,
			input.heading, input.radius, input.searchRadius, input.avoidRadius, input.searchedRadius);
		Log("spawn dimensions: front %.6f rear %.6f halfTrack %.6f cg %.6f tilt %.9f roughness %.6f captured %u omitted %u available %u",
			input.front, input.rear, input.halfTrack, input.cgHeight, input.tilt, input.roughness,
			count_, omitted_, Enabled() ? 1u : 0u);
		for (uint32_t i = 0; i < count_; ++i) {
			const auto& candidate = candidates_[i];
			Log("spawn candidate: %u ring %d spoke %d xy %.6f/%.6f reason %s probe %s sample %d fitted %u pitch %.9f roll %.9f roughness %.6f",
				i, candidate.ring, candidate.spoke, candidate.x, candidate.y, candidate.reason,
				candidate.probe, candidate.failedSample, candidate.fitted ? 1u : 0u,
				candidate.pitch, candidate.roll, candidate.roughness);
			for (uint32_t j = 0; j < 5; ++j) {
				const auto& sample = candidate.samples[j];
				if (!sample.source && !sample.probed) continue;
				Log("spawn sample: %u/%u datum %.6f source %u probed %u valid %u ground %.6f normal %.6f owner %08X base %08X layer %u collision %u motion %u material %d",
					i, j, sample.datum, sample.source, sample.probed ? 1u : 0u, sample.valid ? 1u : 0u,
					sample.ground, sample.normal, sample.owner, sample.base, sample.layer,
					sample.collision, sample.motion, sample.material);
			}
		}
		Log("spawn search end: base %08X captured %u omitted %u", base_, count_, omitted_);
	}
}
