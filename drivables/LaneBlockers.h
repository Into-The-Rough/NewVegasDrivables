#pragma once
#include "src/LaneRoad.h"
#include "drivables/RoadObstacles.h"
#include <cstdint>
#include <vector>

//what stands on each patrol road in lane terms: the solid statics its loaded cells hold, reread while a ride is on it,
//and things a ride's sweep stood stopped behind, learned for a while
namespace Drivables::LaneBlockers {
	constexpr float kStaticsScan = 2.0f; //seconds between reads of a ridden road's statics
	constexpr float kLearnedFor = 60.0f;

	//roads indexed as PatrolRoads::Roads, ridden marks those with a bound ride, indices borrows the network's bucket indices when built
	void Update(const std::vector<Lanes::Road>& roads, const std::vector<uint8_t>& ridden, uint32_t generation, float dt,
		const std::vector<RoadObstacles::Index>* indices = nullptr);
	//one list per road, null before the first update
	const std::vector<Lanes::Blocker>* Blockers();
	//one road's list, null when it has none yet
	const std::vector<Lanes::Blocker>* BlockersOf(uint32_t road);
	//shape is the road as the lanes read it now
	void Learn(const Lanes::Road& shape, uint32_t road, uint32_t ref, Lanes::Point at);
	//the road the lanes read has changed shape: its statics are looked for and projected on it again, learned things and
	//keep-outs with them
	void Reshaped(uint32_t road, const Lanes::Road& shape);
	void Reset();
}
