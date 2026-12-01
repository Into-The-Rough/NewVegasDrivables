#pragma once
#include <cstdint>
#include <memory>

namespace Drivables::SpawnSearchDiagnostics {

	struct Point {
		float x = 0, y = 0, z = 0;
	};

	struct Input {
		uint32_t anchor = 0, cell = 0, world = 0, filter = 0;
		Point centre, avoid;
		float heading = 0, radius = 0, searchRadius = 0, avoidRadius = 0;
		float front = 0, rear = 0, halfTrack = 0, cgHeight = 0;
		float tilt = 0, roughness = 0, searchedRadius = 0;
	};

	struct Sample {
		float datum = 0, ground = 0, normal = 0;
		uint32_t source = 0, owner = 0, base = 0, layer = 0;
		uint32_t collision = 0, motion = 0;
		int32_t material = -1;
		bool probed = false, valid = false;
	};

	struct Candidate {
		int32_t ring = 0, spoke = 0, failedSample = -1;
		float x = 0, y = 0, pitch = 0, roll = 0, roughness = 0;
		const char* reason = "pending";
		const char* probe = "none";
		bool fitted = false;
		Sample samples[5];
	};

	class Search {
		uint32_t base_ = 0, count_ = 0, omitted_ = 0;
		std::unique_ptr<Candidate[]> candidates_;

	public:
		static constexpr uint32_t kCapacity = 1024;
		Input input;
		explicit Search(uint32_t base);
		~Search();

		bool Enabled() const { return candidates_ != nullptr; }

		Candidate* Next(int32_t ring, int32_t spoke, float x, float y);
	};
}
