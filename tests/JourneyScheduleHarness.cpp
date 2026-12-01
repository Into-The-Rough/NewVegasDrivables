#include "../drivables/JourneySchedule.h"
#include <cassert>
#include <cstdio>

int main()
{
	using namespace Drivables;
	using JourneyLedger::Stage;
	//two trips meeting at marker 20: trip 0 runs 10 to 20, trip 1 runs 20 to 30; each road is 2800 units in ten seconds
	struct Content {
		JourneyContent::Trip trips[2];
		unsigned randomCalls = 0, pick = 0;
		const JourneyContent::Trip& Roads(unsigned i) { static JourneyContent::Trip none; return i < 2 ? trips[i] : none; }
		unsigned Edges(unsigned anchor, unsigned* out, unsigned) {
			unsigned n = 0;
			for (unsigned i = 0; i < 2; ++i) if (trips[i].stops[0].anchor == anchor || trips[i].stops[1].anchor == anchor) out[n++] = i;
			return n;
		}
		unsigned Random(unsigned n) { ++randomCalls; return pick % n; }
	} content;
	for (unsigned t = 0; t < 2; ++t) {
		auto& trip = content.trips[t];
		for (unsigned direction=0; direction<2; ++direction) {
			auto& road = trip.roads[direction];
			for (unsigned i=0; i<=10; ++i) {
				road.nodes.push_back({{0, float(i*280), 0}, 180, 100, 4, true});
				trip.travelSeconds[direction].push_back(i);
			}
			assert(!RoadSectionFollow::Prepare(road));
			trip.stops[direction].seconds = 20;
		}
		trip.stops[0].anchor = 10+t*10; trip.stops[1].anchor = 20+t*10;
		trip.valid = true;
	}
	JourneyLedger::Entry e;
	e.stage = Stage::Riding; e.suspended = true; e.legs = 3;
	JourneySchedule::Advance(e, content, 5);
	assert(e.stage == Stage::Riding && e.progress == 1400 && e.direction == 0 && e.trip == 0);
	JourneySchedule::Advance(e, content, 7);
	assert(e.stage == Stage::Activity && e.seconds == 2 && e.direction == 0 && e.legs == 3);
	//the stop ends at marker 20: both trips meet there, the roll picks trip 1 outward
	content.pick = 1;
	JourneySchedule::Advance(e, content, 19);
	assert(content.randomCalls == 1 && e.trip == 1 && e.direction == 0 && e.legs == 2 && e.stage == Stage::Riding && e.progress == 280);
	//at marker 30 only trip 1 arrives, so the rider turns back along it
	JourneySchedule::Advance(e, content, 9+20);
	assert(e.trip == 1 && e.direction == 1 && e.legs == 1 && e.stage == Stage::Riding && std::fabs(e.progress) < .01f);
	//the last leg ends the journey at marker 20 after its stop
	JourneySchedule::Advance(e, content, 10+20+5);
	assert(e.stage == Stage::Finished && e.legs == 0);
	//an unsuspended or finished entry is left alone
	e = {}; e.stage = Stage::Riding; e.legs = 2; JourneySchedule::Advance(e, content, 100); assert(e.progress == 0);
	e.suspended = true; e.stage = Stage::Finished; JourneySchedule::Advance(e, content, 100); assert(e.stage == Stage::Finished);
	//the walk back counts as the stop, a long jump crosses several legs at once
	e = {}; e.suspended = true; e.stage = Stage::WalkToBike; e.seconds = 15; e.legs = 2; e.trip = 0; content.pick = 0;
	JourneySchedule::Advance(e, content, 5+10+20+1);
	assert(e.stage == Stage::Finished);
	//the loaded path uses the same choice: from trip 0's far end the trip leading on is taken before the way back, whatever the roll
	e = {}; e.stage = Stage::WalkToBike; e.legs = 2; e.trip = 0; content.pick = 0;
	assert(JourneySchedule::NextLeg(e, content) && e.trip == 1 && e.direction == 0 && e.legs == 1 && e.stage == Stage::Riding);
	assert(!JourneySchedule::NextLeg(e, content) && e.stage == Stage::Finished && e.legs == 0);
	//a loaded bicycle parked 300 units from trip 1's start cannot take it, so it turns back along trip 0
	content.trips[1].stops[0].parkingAt[0] = 300; e = {}; e.stage = Stage::WalkToBike; e.legs = 2; e.trip = 0; content.pick = 1;
	float standing[3] = {0, 0, 0};
	assert(JourneySchedule::NextLeg(e, content, standing) && e.trip == 0 && e.direction == 1);
	content.trips[1].stops[0].parkingAt[0] = 100; e = {}; e.stage = Stage::WalkToBike; e.legs = 2; e.trip = 0;
	assert(JourneySchedule::NextLeg(e, content, standing) && e.trip == 1 && e.direction == 0);
	//a trip whose far end has no anchor (the pilot manifest) turns back along itself
	content.trips[0].stops[1].anchor = 0; e = {}; e.stage = Stage::Activity; e.legs = 2; e.trip = 0;
	assert(JourneySchedule::NextLeg(e, content) && e.trip == 0 && e.direction == 1);
	std::puts("journey schedule contracts passed");
}
