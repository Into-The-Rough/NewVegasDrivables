#pragma once
#include <cstdint>

class NiTriBasedGeom;

namespace Drivables::BicycleRoadPatch {
	struct Storage;

	class Cache {
		Storage* storage = nullptr;
		uint32_t reads = 0, tests = 0;

	public:
		Cache();
		~Cache();
		Cache(const Cache&) = delete;
		Cache& operator=(const Cache&) = delete;
		bool Query(NiTriBasedGeom* geometry, float x, float y, float ceiling, float& height, float& normal);

		uint32_t Reads() const { return reads; }

		uint32_t Tests() const { return tests; }
	};
}
