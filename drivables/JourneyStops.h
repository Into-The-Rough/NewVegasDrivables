#pragma once
#include "JourneyLedger.h"
#include "JourneyContent.h"

class TESObjectREFR;

namespace Drivables::JourneyStops
{
	//each journey owns two created activity markers standing at its trip's activity places
	bool Place(JourneyLedger::Entry& entry, const JourneyContent::Trip& trip);
	TESObjectREFR* Marker(unsigned id);
	void Retire(JourneyLedger::Entry& entry);
}
