#pragma once
#include "dynamics/MineKeepOut.h"
#include "dynamics/RoadSectionFollow.h"

class TESObjectCELL;
class TESObjectREFR;

namespace Drivables::MineHazards {
	//who reads the live mines, each calls Gather once a frame while it wants them
	enum User : UInt32 {
		kJourneys = 1,
		kLanes = 2,
		kPilot = 4
	};

	//reads the live mines from the process lists every so often while a user wants them, main thread only, outside the AI phase
	void Gather(float dt, UInt32 user);
	//that user no longer wants them, they are forgotten once nobody does
	void Release(UInt32 user);
	void Reset();
	//the mines last read, values with their keep-out radius
	UInt32 Mines(const MineKeepOut::Mine*& out);
	//the worldspace of an exterior, the cell of an interior, as a mine's space is kept
	UInt32 Space(const TESObjectCELL* cell);
	//the nearest live mine whose keep-out the ride's lane enters, in the ride's own worldspace or cell
	MineKeepOut::Cut Nearest(TESObjectREFR* ride, const RoadSectionFollow::Point& from, const RoadSectionFollow::Point& mid,
		const RoadSectionFollow::Point& target, float halfWidth);
}
