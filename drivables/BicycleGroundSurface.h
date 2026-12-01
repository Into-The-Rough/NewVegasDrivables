#pragma once
#include <optional>
#include <cstdint>
#include "drivables/BicycleRoads.h"
#include "drivables/BicycleRoadPatch.h"

namespace Drivables::WheelClearance {
	struct Scene;
}

namespace Drivables::BicycleGroundSurface {
	class Probe {
		struct Slot {
			uint32_t owner = 0;
			std::optional<NiPick> pick;
		};

		const WheelClearance::Scene& scene;
		Slot slots[BicycleRoads::kCapacity + 4];
		uint32_t count = 0, queries = 0;
		float rise = 0;
		bool gathered = false;
		BicycleRoads::Candidates roads;
		BicycleRoadPatch::Cache patch;
		uint32_t fullPicks = 0;
		NiPick* Picker(uint32_t owner);
		void Gather();
		bool Height(NiPick& pick, float x, float y, float ceiling, float& height, float& normal);

	public:
		explicit Probe(const WheelClearance::Scene& scene) : scene(scene) {}

		Probe(const Probe&) = delete;
		Probe& operator=(const Probe&) = delete;
		bool operator()(float x, float y, float z, float& height);

		uint32_t Queries() const { return queries; }

		float Rise() const { return rise; }

		uint32_t Candidates() const { return roads.count; }

		bool Limited() const { return roads.limited; }

		uint32_t FullPicks() const { return fullPicks; }

		uint32_t TriangleReads() const { return patch.Reads(); }

		uint32_t TriangleTests() const { return patch.Tests(); }
	};
}
