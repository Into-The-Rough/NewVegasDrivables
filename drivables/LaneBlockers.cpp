#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/LaneBlockers.h"
#include "drivables/LaneSlices.h"
#include "drivables/Log.h"
#include "drivables/MineHazards.h"
#include "drivables/PatrolRoads.h"
#include "drivables/RoadObstacles.h"
#include "drivables/SceneApi.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Drivables::LaneBlockers {
	constexpr float kCellUnits = 4096.0f;
	constexpr float kLearnedBox = 100.0f; //half size of the box learned at a hit point with no bounds to read
	constexpr float kMoved = 30.0f; //a learned ref moved this far is no longer where it was learned
	constexpr uint32_t kSlicesPerFrame = 1; //statics sliced by rays a frame, the rest keep their bounds box meanwhile
	constexpr float kSliceRetry = 5.0f; //seconds before a static whose rays could not run is tried again
	constexpr float kReprojectEvery = .5f; //seconds between projections of a road's statics as new slices come in
	static float s_reprojectIn = 0;

	//a static's slices, read once for where it stands
	struct Slice {
		Lanes::Footprint print;
		std::vector<Lanes::Footprint> prints;
		float retry = 0;
		bool done = false;
	};

	struct Statics {
		const RoadObstacles::Index* baseIndex = nullptr;
		RoadObstacles::Index index;
		std::vector<Lanes::Footprint> seen;
		std::vector<Slice> slices;
		std::vector<Lanes::Blocker> blockers;
		float scanIn = 0;
		//statics wait to be sliced, and the blockers wait to be projected again from new slices
		bool pending = false, stale = false, reshaped = false;
	};

	struct Learned {
		uint32_t road = 0, ref = 0;
		Lanes::Footprint print;
		std::vector<Lanes::Blocker> blockers;
		Lanes::Point origin;
		float age = 0;
		bool watched = false;
	};

	static std::vector<Statics> s_statics;
	static std::vector<std::vector<Lanes::Blocker>> s_all;
	static std::vector<Learned> s_learned;
	//the live mines' keep-outs on each road, and the mines and ridden roads they were projected for
	static std::vector<std::vector<Lanes::Blocker>> s_keepOuts;
	static std::vector<MineKeepOut::Mine> s_keptMines;
	static std::vector<uint8_t> s_keptRidden;
	static std::vector<uint8_t> s_dirty;
	static uint32_t s_generation = 0, s_sliceRoad = 0;
	static bool s_built = false;

	static bool Same(const Lanes::Footprint& a, const Lanes::Footprint& b)
	{
		return a.ref == b.ref && std::fabs(a.x - b.x) < 1 && std::fabs(a.y - b.y) < 1 && std::fabs(a.z - b.z) < 1 && std::fabs(a.yaw - b.yaw) < .01f;
	}

	static Slice* SliceOf(Statics& statics, const Lanes::Footprint& print)
	{
		for (auto& slice : statics.slices)
			if (slice.print.ref == print.ref) return &slice;
		return nullptr;
	}

	//each static by its slices where they are read for where it stands, by its bounds box until then
	static void Reproject(Statics& statics, const Lanes::Road& road)
	{
		static std::vector<Lanes::Footprint> prints;
		prints.clear();
		for (const auto& print : statics.seen) {
			const Slice* slice = SliceOf(statics, print);
			if (slice && slice->done && Same(slice->print, print)) prints.insert(prints.end(), slice->prints.begin(), slice->prints.end());
			else prints.push_back(print);
		}
		Lanes::Project(road, prints.data(), uint32_t(prints.size()), statics.blockers);
	}

	//the next static on a ridden road whose slices are not read for where it stands and whose box meets the road
	static bool SliceNext(const std::vector<Lanes::Road>& roads, const std::vector<uint8_t>& ridden)
	{
		static std::vector<Lanes::Blocker> boxes;
		for (uint32_t n = 0; n < roads.size(); ++n) {
			uint32_t r = (s_sliceRoad + n) % uint32_t(roads.size());
			if (r >= ridden.size() || !ridden[r] || !roads[r].ready || !s_statics[r].pending) continue;
			Statics& statics = s_statics[r];
			bool waiting = false;
			for (const auto& print : statics.seen) {
				Slice* slice = SliceOf(statics, print);
				if (slice && Same(slice->print, print) && (slice->done || slice->retry > 0)) {
					waiting |= !slice->done;
					continue;
				}
				if (!slice) {
					statics.slices.emplace_back();
					slice = &statics.slices.back();
				}
				slice->print = print;
				slice->prints.clear();
				Lanes::Project(roads[r], &print, 1, boxes);
				//a static clear of the road has nothing to slice and is never looked at again where it stands
				if (boxes.empty()) {
					slice->done = true;
					slice->retry = 0;
					continue;
				}
				slice->done = LaneSlices::Slice(r, roads[r], print, slice->prints);
				slice->retry = slice->done ? 0 : kSliceRetry;
				s_sliceRoad = r;
				if (slice->done) statics.stale = true;
				return true;
			}
			statics.pending = waiting;
		}
		return false;
	}

	static void Describe(uint32_t road, const char* kind, const Lanes::Blocker& b)
	{
		TESForm* form = b.ref ? LookupForm(b.ref) : nullptr;
		TESForm* base = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form)->baseForm : nullptr;
		const char* editorID = base ? base->GetEditorID() : nullptr;
		const char* model = base ? base->GetModelPath() : nullptr;
		char id[16];
		snprintf(id, sizeof id, "%08X", base ? base->refID : 0);
		Log("lanes: %s %s %08X %s %s, along %.0f to %.0f, across %.0f to %.0f", PatrolRoads::RoadName(road), kind, b.ref,
			editorID && *editorID ? editorID : id, model && *model ? model : "-", b.begin, b.end, b.low, b.high);
	}

	//a static once seen stays until its cell is read again without it
	static bool Scan(uint32_t r, const Lanes::Road& road)
	{
		Statics& statics = s_statics[r];
		static std::vector<Lanes::Footprint> found;
		static std::vector<RoadObstacles::Cell> cells;
		const RoadObstacles::Index& index = !statics.reshaped && statics.baseIndex ? *statics.baseIndex : statics.index;
		if (!RoadObstacles::Gather(index, found, cells)) return false;
		auto loaded = [&](float x, float y) {
			int cx = (int)std::floor(x / kCellUnits), cy = (int)std::floor(y / kCellUnits);
			for (const auto& cell : cells)
				if (cell.x == cx && cell.y == cy) return true;
			return false;
		};
		bool changed = false;
		for (auto it = statics.seen.begin(); it != statics.seen.end();) {
			bool present = std::any_of(found.begin(), found.end(), [&](const auto& f) { return Same(f, *it); });
			if (!present && loaded(it->x, it->y)) {
				it = statics.seen.erase(it);
				changed = true;
			} else ++it;
		}
		for (const auto& f : found) {
			if (std::any_of(statics.seen.begin(), statics.seen.end(), [&](const auto& s) { return Same(s, f); })) continue;
			statics.seen.push_back(f);
			changed = true;
		}
		if (!changed) return false;
		statics.pending = true;
		statics.stale = false;
		Reproject(statics, road);
		Log("lanes: %s, %u statics near it, %u on it", PatrolRoads::RoadName(r), uint32_t(statics.seen.size()), uint32_t(statics.blockers.size()));
		for (const auto& b : statics.blockers) Describe(r, "static", b);
		return true;
	}

	static void Rebuild(uint32_t r)
	{
		auto& all = s_all[r];
		all = s_statics[r].blockers;
		for (const auto& learned : s_learned)
			if (learned.road == r) all.insert(all.end(), learned.blockers.begin(), learned.blockers.end());
		if (r < s_keepOuts.size()) all.insert(all.end(), s_keepOuts[r].begin(), s_keepOuts[r].end());
	}

	static bool SameMine(const MineKeepOut::Mine& a, const MineKeepOut::Mine& b)
	{
		return a.refID == b.refID && a.x == b.x && a.y == b.y && a.z == b.z && a.radius == b.radius;
	}

	static bool SameBlocker(const Lanes::Blocker& a, const Lanes::Blocker& b)
	{
		return a.ref == b.ref && a.begin == b.begin && a.end == b.end && a.low == b.low && a.high == b.high;
	}

	//the live mines in the player's world stand on each ridden road as keep-outs, projected again only when the mines read or
	//the ridden roads differ
	static void KeepOuts(const std::vector<Lanes::Road>& roads, const std::vector<uint8_t>& ridden, float dt)
	{
		const bool riding = std::find(ridden.begin(), ridden.end(), uint8_t(1)) != ridden.end();
		if (riding) MineHazards::Gather(dt, MineHazards::kLanes);
		else MineHazards::Release(MineHazards::kLanes);
		static std::vector<MineKeepOut::Mine> here;
		here.clear();
		if (riding) {
			const MineKeepOut::Mine* mines = nullptr;
			const UInt32 count = MineHazards::Mines(mines);
			PlayerCharacter* player = PlayerCharacter::GetSingleton();
			const UInt32 space = MineHazards::Space(player ? player->parentCell : nullptr);
			for (UInt32 i = 0; i < count; ++i)
				if (space && mines[i].space == space) here.push_back(mines[i]);
		}
		if (s_keepOuts.size() != roads.size()) s_keepOuts.assign(roads.size(), {});
		if (here.size() == s_keptMines.size() && std::equal(here.begin(), here.end(), s_keptMines.begin(), SameMine) && ridden == s_keptRidden) return;
		s_keptMines = here;
		s_keptRidden = ridden;
		static std::vector<Lanes::Footprint> prints;
		static std::vector<Lanes::Point> outlines;
		prints.resize(here.size());
		outlines.resize(here.size() * Lanes::kKeepOutSides);
		for (size_t i = 0; i < here.size(); ++i)
			Lanes::KeepOut({here[i].x, here[i].y, here[i].z}, here[i].radius, here[i].radius + MineKeepOut::kHeightGate, here[i].refID,
				&outlines[i * Lanes::kKeepOutSides], prints[i]);
		static std::vector<Lanes::Blocker> projected;
		for (uint32_t r = 0; r < roads.size(); ++r) {
			projected.clear();
			if (r < ridden.size() && ridden[r] && roads[r].ready && !prints.empty()) Lanes::Project(roads[r], prints.data(), uint32_t(prints.size()), projected);
			auto& kept = s_keepOuts[r];
			if (projected.size() == kept.size() && std::equal(projected.begin(), projected.end(), kept.begin(), SameBlocker)) continue;
			kept = projected;
			if (r < s_dirty.size()) s_dirty[r] = 1;
			Log("lanes: %s, %u mine keep-outs on it", PatrolRoads::RoadName(r), uint32_t(kept.size()));
			for (const auto& b : kept)
				Log("lanes: %s mine %08X, along %.0f to %.0f, across %.0f to %.0f", PatrolRoads::RoadName(r), b.ref, b.begin, b.end, b.low, b.high);
		}
	}

	//disabled, deleted or moved since it was learned
	static bool Gone(const Learned& learned)
	{
		TESForm* form = LookupForm(learned.ref);
		if (!form || !form->GetIsReference()) return true;
		auto* ref = static_cast<TESObjectREFR*>(form);
		return ref->IsDeleted() || ref->GetDisabled() || std::fabs(ref->position.x - learned.origin.x) > kMoved
			|| std::fabs(ref->position.y - learned.origin.y) > kMoved || std::fabs(ref->position.z - learned.origin.z) > kMoved;
	}

	void Update(const std::vector<Lanes::Road>& roads, const std::vector<uint8_t>& ridden, uint32_t generation, float dt,
		const std::vector<RoadObstacles::Index>* indices)
	{
		if (!s_built || generation != s_generation || s_statics.size() != roads.size()) {
			RoadObstacles::Reset();
			s_statics.clear();
			s_statics.resize(roads.size());
			s_learned.clear();
			s_keepOuts.assign(roads.size(), {});
			s_keptMines.clear();
			s_keptRidden.clear();
			s_all.assign(roads.size(), {});
			for (uint32_t r = 0; r < roads.size(); ++r) {
				if (indices && r < indices->size()) s_statics[r].baseIndex = &(*indices)[r];
				else RoadObstacles::Build(roads[r], s_statics[r].index);
			}
			s_generation = generation;
			s_built = true;
		}
		s_dirty.assign(roads.size(), 0);
		uint32_t due = uint32_t(roads.size());
		for (uint32_t r = 0; r < roads.size(); ++r) {
			if (r >= ridden.size() || !ridden[r] || !roads[r].ready) continue;
			auto& remaining = s_statics[r].scanIn;
			remaining -= dt;
			if (remaining <= 0 && (due == roads.size() || remaining < s_statics[due].scanIn)) due = r;
		}
		if (due < roads.size() && RoadObstacles::Advance()) {
			s_statics[due].scanIn = kStaticsScan;
			if (Scan(due, roads[due])) s_dirty[due] = 1;
		}
		for (auto& statics : s_statics)
			for (auto& slice : statics.slices) slice.retry -= dt;
		for (uint32_t r = 0; r < s_statics.size(); ++r)
			for (const auto& slice : s_statics[r].slices)
				if (!slice.done && slice.retry <= 0) s_statics[r].pending = true;
		for (uint32_t n = 0; n < kSlicesPerFrame && SliceNext(roads, ridden); ++n) {}
		KeepOuts(roads, ridden, dt);
		if ((s_reprojectIn -= dt) <= 0) {
			s_reprojectIn = kReprojectEvery;
			for (uint32_t r = 0; r < s_statics.size(); ++r)
				if (s_statics[r].stale && r < roads.size()) {
					s_statics[r].stale = false;
					Reproject(s_statics[r], roads[r]);
					s_dirty[r] = 1;
				}
		}
		for (auto it = s_learned.begin(); it != s_learned.end();) {
			it->age += dt;
			if (it->age < kLearnedFor && !(it->watched && Gone(*it))) {
				++it;
				continue;
			}
			Log("lanes: %s forgets %08X after %.0fs", PatrolRoads::RoadName(it->road), it->ref, it->age);
			if (it->road < s_dirty.size()) s_dirty[it->road] = 1;
			it = s_learned.erase(it);
		}
		for (uint32_t r = 0; r < roads.size(); ++r)
			if (s_dirty[r]) Rebuild(r);
	}

	const std::vector<Lanes::Blocker>* Blockers() { return s_all.empty() ? nullptr : s_all.data(); }

	const std::vector<Lanes::Blocker>* BlockersOf(uint32_t road) { return road < s_all.size() ? &s_all[road] : nullptr; }

	void Learn(const Lanes::Road& shape, uint32_t road, uint32_t ref, Lanes::Point at)
	{
		if (!ref || road >= s_all.size() || !shape.ready) return;
		for (auto& learned : s_learned)
			if (learned.road == road && learned.ref == ref) {
				learned.age = 0;
				return;
			}
		Learned learned;
		learned.road = road;
		learned.ref = ref;
		TESForm* form = LookupForm(ref);
		//a living thing moves on, it is never a blocker the lanes route round
		if (form && form->IsActor()) return;
		auto* hit = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form) : nullptr;
		learned.watched = hit && !hit->IsDeleted() && !hit->GetDisabled();
		if (learned.watched) learned.origin = {hit->position.x, hit->position.y, hit->position.z};
		//a landform's bounds would overstate it, its hit point stands for it as anything unmeasured does
		bool boxed = learned.watched && RoadObstacles::Box(hit, learned.print)
			&& (std::max)(learned.print.maxX - learned.print.minX, learned.print.maxY - learned.print.minY) <= RoadObstacles::kLargest;
		if (!boxed) {
			learned.print = {};
			learned.print.x = at.x;
			learned.print.y = at.y;
			learned.print.z = at.z;
			learned.print.minX = learned.print.minY = learned.print.minZ = -kLearnedBox;
			learned.print.maxX = learned.print.maxY = learned.print.maxZ = kLearnedBox;
			learned.print.ref = ref;
		}
		Lanes::Project(shape, &learned.print, 1, learned.blockers);
		for (auto& b : learned.blockers) {
			b.kind = Lanes::BlockerKind::Learned;
			Describe(road, boxed ? "learned" : "learned at its hit", b);
		}
		if (learned.blockers.empty())
			Log("lanes: %s learns %08X at %.0f/%.0f/%.0f, off its lanes", PatrolRoads::RoadName(road), ref, at.x, at.y, at.z);
		s_learned.push_back(std::move(learned));
		Rebuild(road);
	}

	void Reshaped(uint32_t road, const Lanes::Road& shape)
	{
		if (road >= s_statics.size() || road >= s_all.size()) return;
		Statics& statics = s_statics[road];
		RoadObstacles::Build(shape, statics.index);
		statics.reshaped = true;
		statics.scanIn = 0;
		Reproject(statics, shape);
		for (auto& learned : s_learned) {
			if (learned.road != road) continue;
			Lanes::Project(shape, &learned.print, 1, learned.blockers);
			for (auto& b : learned.blockers) b.kind = Lanes::BlockerKind::Learned;
		}
		//the mines' keep-outs are projected again on the next update
		s_keptRidden.clear();
		Rebuild(road);
		Log("lanes: %s reshaped, %u nodes, statics and learned things projected again", PatrolRoads::RoadName(road), uint32_t(shape.nodes.size()));
	}

	void Reset()
	{
		MineHazards::Release(MineHazards::kLanes);
		s_statics.clear();
		s_all.clear();
		s_learned.clear();
		s_keepOuts.clear();
		s_keptMines.clear();
		s_keptRidden.clear();
		s_dirty.clear();
		s_built = false;
	}
}
