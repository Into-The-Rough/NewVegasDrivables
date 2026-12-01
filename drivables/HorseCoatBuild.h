#pragma once
#include "HorseCoatBuildPolicy.h"
#include <vector>

namespace Drivables::HorseCoatBuild {
	using Bytes = std::vector<uint8_t>;
	using HorseCoatBuildPolicy::State;

	//levels follow the baker's PIL box resize from the full field, rounded per pass
	struct Field {
		std::vector<Bytes> levels;
	};

	struct Inputs {
		const Bytes* clean = nullptr;
		const Bytes* fullWet = nullptr;
		const Bytes* normal = nullptr;
		const Field* fields[HorseCoatBuildPolicy::kFields] = {};
	};

	struct Result {
		Bytes dds;
		uint32_t encoded = 0, blocks = 0;
		const char* error = nullptr;
	};

	bool LoadField(const uint8_t* dds, size_t size, Field& out);
	uint32_t DiffuseFields(const State& state);
	uint32_t NormalFields(const State& state);
	bool BuildDiffuse(const Inputs& inputs, const State& state, Result& out);
	bool BuildNormal(const Inputs& inputs, const State& state, Result& out);
	void DecodeDxt1(const uint8_t* block, uint8_t (&rgba)[64]);
	void DecodeDxt5Alpha(const uint8_t* block, uint8_t (&alpha)[16]);
}
