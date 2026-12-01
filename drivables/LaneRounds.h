#pragma once
#include "src/LaneTraffic.h"
#include <cstdint>
#include <vector>

//the ground beside a patrol road where the statics shut it for a ride, read a few probes a frame, and the road with its reach
//grown by what is rideable there, which the lanes read in place of the plain road while rides are on that stretch
namespace Drivables::LaneRounds {
	constexpr uint32_t kProbesPerFrame = 12; //ground and water probes a frame spends reading, all stretches together
	constexpr float kLead = 1500.0f; //along before and after a shut stretch the ground is read, the room to swing out and back
	constexpr float kKeep = 60.0f; //s a grown reach stays once no ride is on its stretch
	constexpr uint32_t kMaxStretches = 4;

	//plain holds the patrol roads, view the roads the lanes read, entries swapped for grown roads and back here. rides and plans
	//are last frame's: a plan the statics shut asks for its stretch to be read, a ride on a stretch keeps it. a road whose shape
	//changes is handed to LaneBlockers again. true when any road in view changed shape
	bool Update(const std::vector<Lanes::Road>& plain, std::vector<Lanes::Road>& view, const std::vector<Lanes::Ride>& rides,
		const std::vector<Lanes::Plan>& plans, float dt);
	//the ground beside a road is still being read for this ride or near its along, so its shut stretch is not given up on yet
	bool Pending(uint32_t road, uint32_t vehicle, float along);
	void Reset();
}
