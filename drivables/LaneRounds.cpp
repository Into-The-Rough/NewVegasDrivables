#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/LaneRounds.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/LaneBlockers.h"
#include "drivables/Log.h"
#include "drivables/PatrolRoads.h"
#include "drivables/RoadsideGround.h"
#include "drivables/SceneApi.h"
#include <algorithm>
#include <cmath>

namespace Drivables::LaneRounds {
	//readings outward from the reach on each flank of a station, the last at kRoadsideReach
	constexpr uint32_t kReadings = uint32_t((Lanes::kRoadsideReach + RoadsideGround::kStep - 1) / RoadsideGround::kStep);

	struct Stretch {
		uint32_t road = 0, vehicle = 0;
		//the forward along the statics shut, and the ground read every kStep from ground.begin either side of it
		float shutBegin = 0, shutEnd = 0;
		Lanes::Roadside ground;
		uint32_t stations = 0;
		//where the read stands: station, flank (0 left, 1 right) and reading, the last height walked out over, and the heights
		//of this station's and the last station's readings on the flank, NaN past where the ground gave out
		uint32_t station = 0, reading = 0;
		uint8_t flank = 0;
		float last = 0, extent = 0;
		float row[2][kReadings] = {}, before[2][kReadings] = {};
		//s with no ride on it
		float idle = 0;
		bool done = false, grew = false;
	};

	static std::vector<Stretch> s_stretches;

	static void Shape(const std::vector<Lanes::Road>& plain, std::vector<Lanes::Road>& view, uint32_t road)
	{
		static std::vector<Lanes::Roadside> grown;
		grown.clear();
		for (const Stretch& s : s_stretches)
			if (s.road == road && s.grew) grown.push_back(s.ground);
		const char* why = nullptr;
		if (grown.empty()) view[road] = plain[road];
		else if ((why = Lanes::Widen(plain[road], grown.data(), uint32_t(grown.size()), view[road]))) {
			Log("lanes: %s could not grow its reach (%s), the plain road stands", PatrolRoads::RoadName(road), why);
			view[road] = plain[road];
		}
		LaneBlockers::Reshaped(road, view[road]);
	}

	//one probe of a stretch's read, false when it has ended. the vehicle and its cell are looked up each frame, never kept past it
	static bool Read(Stretch& s, const Lanes::Road& road, TESObjectREFR* vehicle, TESObjectCELL* cell, UInt32 filter, uint32_t& budget)
	{
		const float along = s.ground.begin + float(s.station) * s.ground.step;
		const Lanes::Station st = Lanes::At(road, along);
		const float edge = s.flank ? st.right : st.left;
		if (!s.reading) {
			s.last = st.centre.z;
			s.extent = 0;
		}
		const float offset = edge + (std::min)(float(s.reading + 1) * RoadsideGround::kStep, Lanes::kRoadsideReach);
		const Lanes::Point at = Lanes::Place(road, along, s.flank ? offset : -offset);
		const NiVector3 point(at.x, at.y, st.centre.z);
		GroundProbePolicy policy;
		policy.above = 160;
		policy.below = 240;
		policy.ignoreWater = true;
		float height = 0, up = 0;
		const bool found = RoadsideGround::Floor(point, filter, vehicle, &policy, height, up);
		--budget;
		const float beside = s.before[s.flank][s.reading];
		//the first reading is walked out to from the centre line at the road's level
		bool rideable = RoadsideGround::Rideable(found, height, up, st.centre.z, s.last, s.reading ? RoadsideGround::kStep : offset)
			&& !(std::isfinite(beside) && std::fabs(height - beside) > s.ground.step * RoadsideGround::kGrade);
		if (rideable) {
			if (budget) --budget;
			rideable = !RoadsideGround::Wet(point, cell, height);
		}
		s.row[s.flank][s.reading] = rideable ? height : NAN;
		if (rideable) {
			s.last = height;
			s.extent = offset - edge;
		}
		if (rideable && ++s.reading < kReadings) return true;
		for (uint32_t i = rideable ? kReadings : s.reading; i < kReadings; ++i) s.row[s.flank][i] = NAN;
		//the reach grows by the ground read less the verge, so a body on the verge is still on ground read
		const float growth = (std::max)(0.0f, s.extent - Lanes::kVerge);
		(s.flank ? s.ground.right : s.ground.left)[s.station] = growth;
		s.grew = s.grew || growth > 0;
		std::copy(std::begin(s.row[s.flank]), std::end(s.row[s.flank]), std::begin(s.before[s.flank]));
		s.reading = 0;
		if (++s.flank < 2) return true;
		s.flank = 0;
		return ++s.station < s.stations;
	}

	static void Ask(const Lanes::Road& road, uint32_t index, float begin, float end, uint32_t vehicle)
	{
		if (!std::isfinite(begin) || !std::isfinite(end) || !std::isfinite(road.length) || !(road.length >= 0) || end < begin) return;
		for (Stretch& s : s_stretches)
			if (s.road == index && begin <= s.shutEnd + kLead && end >= s.shutBegin - kLead) return;
		if (s_stretches.size() >= kMaxStretches) return;
		const float from = std::clamp(begin - kLead, 0.0f, road.length);
		const float to = std::clamp(end + kLead, from, road.length);
		if (!(RoadsideGround::kStep > 0)) return;
		Stretch s;
		s.road = index;
		s.vehicle = vehicle;
		s.shutBegin = begin;
		s.shutEnd = end;
		s.ground.begin = from;
		s.ground.step = RoadsideGround::kStep;
		s.stations = uint32_t((to - from) / s.ground.step) + 1;
		s.ground.left.assign(s.stations, 0.0f);
		s.ground.right.assign(s.stations, 0.0f);
		for (auto& flank : s.before) std::fill(std::begin(flank), std::end(flank), NAN);
		s_stretches.push_back(std::move(s));
		Log("lanes: %s shut from %.0f to %.0f for %08X, reading the ground beside it over %u stations", PatrolRoads::RoadName(index), begin, end, vehicle,
			s_stretches.back().stations);
	}

	bool Update(const std::vector<Lanes::Road>& plain, std::vector<Lanes::Road>& view, const std::vector<Lanes::Ride>& rides,
		const std::vector<Lanes::Plan>& plans, float dt)
	{
		bool reshaped = false;
		if (view.size() != plain.size()) {
			view = plain;
			s_stretches.clear();
			reshaped = true;
		}
		for (const Lanes::Plan& plan : plans) {
			if (!plan.shut) continue;
			for (const Lanes::Ride& ride : rides)
				if (ride.id == plan.id && ride.road < plain.size() && plain[ride.road].ready) Ask(plain[ride.road], ride.road, plan.shutBegin, plan.shutEnd, ride.id);
		}
		uint32_t budget = kProbesPerFrame;
		for (Stretch& s : s_stretches) {
			if (s.done || !budget) continue;
			TESForm* form = LookupForm(s.vehicle);
			TESObjectREFR* vehicle = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form) : nullptr;
			if (!vehicle || !vehicle->parentCell || s.road >= plain.size()) {
				//the ride that asked is gone: nothing is grown from a read left unfinished
				s.done = true;
				s.grew = false;
				continue;
			}
			const UInt32 filter = VehicleFilterInfo(vehicle, 37);
			TESObjectCELL* cell = vehicle->parentCell;
			//the vehicle is looked up again between probes
			while (budget && !s.done && LookupForm(s.vehicle) == form) s.done = !Read(s, plain[s.road], vehicle, cell, filter, budget);
			if (!s.done) continue;
			const float left = s.ground.left.empty() ? 0.0f : *std::max_element(s.ground.left.begin(), s.ground.left.end());
			const float right = s.ground.right.empty() ? 0.0f : *std::max_element(s.ground.right.begin(), s.ground.right.end());
			Log("lanes: %s ground beside %.0f to %.0f read, %s, left by up to %.0f, right by up to %.0f", PatrolRoads::RoadName(s.road), s.shutBegin, s.shutEnd,
				s.grew ? "its reach grows there" : "nothing rideable, the road stays shut", left, right);
			if (s.grew) {
				Shape(plain, view, s.road);
				reshaped = true;
			}
		}
		//kept while a ride is on its stretch, at the plain road's along, then kKeep more
		for (auto it = s_stretches.begin(); it != s_stretches.end();) {
			bool ridden = false;
			for (const Lanes::Ride& ride : rides)
				ridden = ridden || (ride.road == it->road && ride.along >= it->shutBegin - kLead && ride.along <= it->shutEnd + kLead);
			it->idle = ridden ? 0.0f : it->idle + dt;
			if (it->idle < kKeep) {
				++it;
				continue;
			}
			const uint32_t road = it->road;
			const bool grew = it->grew;
			it = s_stretches.erase(it);
			if (grew && road < plain.size()) {
				Shape(plain, view, road);
				reshaped = true;
				Log("lanes: %s gives up its grown reach, nobody on it for %.0fs", PatrolRoads::RoadName(road), kKeep);
			}
		}
		return reshaped;
	}

	bool Pending(uint32_t road, uint32_t vehicle, float along)
	{
		for (const Stretch& s : s_stretches)
			if (s.road == road && !s.done && (s.vehicle == vehicle || (along >= s.shutBegin - kLead && along <= s.shutEnd + kLead))) return true;
		return false;
	}

	void Reset() { s_stretches.clear(); }
}
