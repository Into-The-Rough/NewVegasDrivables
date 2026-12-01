#pragma once
#include "JourneyContent.h"
#include "JourneyLedger.h"
#include <algorithm>
#include <cmath>

namespace Drivables::JourneySchedule
{
	using JourneyLedger::Entry;
	using JourneyLedger::Stage;
	//a loaded bicycle can only take a trip that starts where it is parked
	constexpr float kLegReach = 120;
	//the leg ends at the far stop: the next one is any catalogue trip leaving that settlement, the way back included
	template <class Content>
	inline bool NextLeg(Entry& e, Content& content, const float* standing = nullptr)
	{
		if (e.legs <= 1) { e.legs = 0; e.stage = Stage::Finished; return false; }
		--e.legs;
		const JourneyContent::Trip& trip = content.Roads(e.trip);
		unsigned anchor = trip.valid ? trip.stops[e.direction ^ 1].anchor : 0;
		unsigned edges[64];
		unsigned count = anchor ? content.Edges(anchor, edges, 64) : 0;
		if (standing) {
			unsigned kept = 0;
			for (unsigned i = 0; i < count; ++i) {
				const JourneyContent::Trip& candidate = content.Roads(edges[i]);
				if (!candidate.valid) continue;
				const float* parking = candidate.stops[candidate.stops[0].anchor == anchor ? 0 : 1].parkingAt;
				if (std::hypot(parking[0]-standing[0], parking[1]-standing[1]) <= kLegReach) edges[kept++] = edges[i];
			}
			count = kept;
		}
		//a trip leading on from here is taken before the way back
		if (count > 1) {
			unsigned kept = 0;
			for (unsigned i = 0; i < count; ++i)
				if (edges[i] != e.trip) edges[kept++] = edges[i];
			if (kept) count = kept;
		}
		if (!count) e.direction ^= 1;
		else {
			unsigned pick = edges[content.Random(count)];
			const JourneyContent::Trip& next = content.Roads(pick);
			if (!next.valid) { e.stage = Stage::Finished; return false; }
			e.trip = pick;
			e.direction = next.stops[0].anchor == anchor ? 0 : 1;
		}
		e.progress = 0; e.seconds = 0; e.observedSeconds = 0;
		e.stage = Stage::Riding;
		return true;
	}
	//the unloaded journey keeps to its timetable: ride, stop, next leg, until its legs run out
	template <class Content>
	inline void Advance(Entry& e, Content& content, double seconds)
	{
		if (!e.suspended || !std::isfinite(seconds) || seconds <= 0) return;
		for (unsigned guard = 0; guard < 64 && seconds > 0 && e.stage != Stage::Finished; ++guard) {
			const JourneyContent::Trip& trip = content.Roads(e.trip);
			if (!trip.valid || e.direction > 1) { e.stage = Stage::Finished; return; }
			const auto& road = trip.roads[e.direction];
			const auto& times = trip.travelSeconds[e.direction];
			if (times.size() < 2 || road.distance.size() != times.size()) { e.stage = Stage::Finished; return; }
			if (e.stage == Stage::Riding || e.stage == Stage::Boarding) {
				unsigned segment = RoadSectionFollow::Segment(road, e.progress);
				segment = (std::min)(segment, static_cast<unsigned>(times.size()-2));
				float span = road.distance[segment+1]-road.distance[segment];
				double share = span > 0 ? std::clamp((e.progress-road.distance[segment])/span, 0.0f, 1.0f) : 0;
				double time = times[segment] + (times[segment+1]-times[segment])*share;
				double remaining = times.back()-time;
				if (seconds < remaining) {
					time += seconds; seconds = 0;
					auto next = std::upper_bound(times.begin(), times.end(), time);
					unsigned i = static_cast<unsigned>(next-times.begin()-1);
					i = (std::min)(i, static_cast<unsigned>(times.size()-2));
					double step = times[i+1]-times[i];
					float part = step > 0 ? static_cast<float>((time-times[i])/step) : 0;
					e.progress = road.distance[i] + (road.distance[i+1]-road.distance[i])*part;
					e.stage = Stage::Riding; e.seconds = 0;
				}
				else {
					seconds -= remaining;
					e.progress = road.distance.back();
					e.stage = Stage::Activity; e.seconds = 0;
				}
			}
			else {
				//parking, the walk, the stop and the walk back are the timetable's stop
				double remaining = (std::max)(0.0, double(trip.stops[e.direction ^ 1].seconds) - e.seconds);
				if (seconds < remaining) { e.seconds += static_cast<float>(seconds); seconds = 0; e.stage = Stage::Activity; }
				else { seconds -= remaining; NextLeg(e, content); }
			}
		}
	}
}
