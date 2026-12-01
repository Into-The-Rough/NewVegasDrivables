#pragma once
#include "src/LaneRoad.h"
#include <cstdint>
#include <unordered_set>
#include <vector>

class TESObjectREFR;

//the statics a road's strip passes, read from the loaded exterior cells as the world stands, never baked
namespace Drivables::RoadObstacles {
	constexpr float kBucket = 1024.0f;
	//a static's middle this far beyond a node's strip may still reach into it
	constexpr float kReach = 700.0f;
	//a landform or building longer than this already shaped the navmesh the strip was built from, its bounds box
	//would overstate it
	constexpr float kLargest = 1600.0f;

	struct Index {
		std::unordered_set<int64_t> buckets;
	};

	//a loaded exterior cell, by its grid coordinates
	struct Cell {
		int x = 0, y = 0;
	};

	int64_t Key(float x, float y);
	//the buckets a road and the reach beyond its edges cover
	void Build(const Lanes::Road& road, Index& index);
	//the statics of the loaded exterior cells standing in the index's buckets, and the cells read. false when no
	//exterior grid is loaded
	bool Gather(const Index& index, std::vector<Lanes::Footprint>& out, std::vector<Cell>& cells);
	//any placed ref's base bounds box, scaled and turned as it stands
	bool Box(const TESObjectREFR* ref, Lanes::Footprint& out);
	void Reset();
}
