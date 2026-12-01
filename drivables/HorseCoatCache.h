#pragma once
#include "HorseCoatBuildPolicy.h"

namespace Drivables::HorseCoatCache {
	enum class Status {
		Ready,
		Pending,
		Failed
	};

	void Configure();
	Status Diffuse(const HorseCoatBuildPolicy::State& state, char* path, size_t size);
	Status Normal(const HorseCoatBuildPolicy::State& state, char* path, size_t size);
}
