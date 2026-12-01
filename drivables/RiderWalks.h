#pragma once
#include <cstdint>

//riders that left their ride walk on to where it was going, the travel lease held against the engine's own
//package evaluation until they arrive or are cleared
namespace Drivables::RiderWalks {
	void Start(uint32_t rider, uint32_t riderBase, uint32_t destination, float x, float y, float radius, bool run = false);
	//the rider no longer walks, its lease is handed back
	void Stop(uint32_t rider);
	//where they were walking to is about to go: every rider walking there stops
	void StopTo(uint32_t destination);
	void Update(float dt);
	void Clear();
}
