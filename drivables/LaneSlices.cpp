#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "drivables/LaneSlices.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/JourneyNavigation.h"
#include "drivables/Log.h"
#include "drivables/PatrolRoads.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/SceneApi.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace Drivables::LaneSlices {
	//the lowest ray runs this far over the ground beneath it, over the smallest step-up any ride kind has
	constexpr float kLowest = Lanes::kStep + JourneyNavigation::kOverClimb;
	constexpr float kHeights[3] = {kLowest, 120.0f, Lanes::kHeadroom - 10.0f}; //over the ground beneath, from over the wheels to the roof of the tallest ride
	constexpr float kPad = 10.0f; //rays start and end this far outside the box's along range
	constexpr uint32_t kPasses = 3; //other things a ray steps past before it counts as blocked by them
	constexpr float kStepPast = 2.0f; //units past another thing's hit a ray goes on from
	constexpr float kSegment = 150.0f; //road a ray runs straight before it follows the road's bend and rise

	enum class Ray : uint8_t {
		Miss,
		Hit,
		Blocked,
		Failed
	};

	//the first place along from-to where the ref's own collision is struck, stepping past anything else in the way
	static Ray Probe(NiVector3 from, NiVector3 to, uint32_t ref, float& fraction)
	{
		const float length = std::hypot(to.x - from.x, to.y - from.y);
		if (!(length > kStepPast)) return Ray::Miss;
		const UInt32 filter = VehicleFilterInfo(nullptr, LAYER_LINEOFSIGHT);
		float start = 0;
		for (uint32_t pass = 0; pass < kPasses; ++pass) {
			NiVector3 at(from.x + (to.x - from.x) * start, from.y + (to.y - from.y) * start, from.z + (to.z - from.z) * start);
			float f = 1;
			bool complete = false;
			UInt32 owner = 0;
			bool hit = SceneQueries::ProbeRay(RideNavigationAccess::RayContext(), {at, to, filter, true, 0, 0, true},
				{&f, nullptr, nullptr, nullptr, nullptr, nullptr, &complete, nullptr, &owner});
			if (!complete) return Ray::Failed;
			if (!hit || !std::isfinite(f) || f < 0 || f >= 1) return Ray::Miss;
			float along = start + (1 - start) * f;
			if (owner == ref) {
				fraction = along;
				return Ray::Hit;
			}
			start = along + kStepPast / length;
			if (start >= 1) return Ray::Miss;
		}
		return Ray::Blocked;
	}

	static uint32_t Pieces(float run) { return (std::max)(1u, uint32_t(std::ceil(std::fabs(run) / kSegment))); }

	//the ground under a place on the road within a step of the road's own level there, else that level
	static float Ground(const Lanes::Road& lanes, float along, float across, UInt32 filter, uint32_t& probes)
	{
		const float level = Lanes::At(lanes, along).centre.z;
		const Lanes::Point at = Lanes::Place(lanes, along, across);
		GroundProbePolicy policy;
		policy.above = policy.below = kLowest;
		policy.ignoreWater = true;
		float height = 0;
		++probes;
		const bool found = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(), {NiVector3(at.x, at.y, level), filter, nullptr, nullptr, &policy},
			{&height});
		return found && std::isfinite(height) && std::fabs(height - level) <= Lanes::kStep ? height : level;
	}

	//the first along from one end of the run to the other where the ref is struck at height over the ground at each piece's ends, following the road
	static Ray Trace(const Lanes::Road& lanes, float across, float from, float to, float height, uint32_t ref, const float* ground, bool backward,
		float& at, uint32_t& rays)
	{
		const float run = to - from;
		const uint32_t pieces = Pieces(run);
		auto rise = [&](uint32_t i) {
			return ground[backward ? pieces - i : i] + height;
		};
		Lanes::Point a = Lanes::Place(lanes, from, across);
		float za = rise(0);
		for (uint32_t i = 0; i < pieces; ++i) {
			const float s0 = from + run * i / pieces, s1 = from + run * (i + 1) / pieces;
			Lanes::Point b = Lanes::Place(lanes, s1, across);
			const float zb = rise(i + 1);
			float f = 0;
			++rays;
			Ray r = Probe(NiVector3(a.x, a.y, za), NiVector3(b.x, b.y, zb), ref, f);
			if (r == Ray::Hit) {
				at = s0 + (s1 - s0) * f;
				return r;
			}
			if (r != Ray::Miss) return r;
			a = b;
			za = zb;
		}
		return Ray::Miss;
	}

	bool Slice(uint32_t road, const Lanes::Road& lanes, const Lanes::Footprint& print, std::vector<Lanes::Footprint>& out)
	{
		out.clear();
		TESForm* form = print.ref ? LookupForm(print.ref) : nullptr;
		auto* ref = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form) : nullptr;
		if (!ref || ref->IsDeleted() || ref->GetDisabled() || !ref->GetRefNiNode()) return false;
		static std::vector<Lanes::Blocker> boxes;
		Lanes::Project(lanes, &print, 1, boxes);
		if (boxes.empty()) return true;
		Lanes::Blocker hull = boxes[0];
		for (const auto& b : boxes) {
			hull.begin = (std::min)(hull.begin, b.begin);
			hull.end = (std::max)(hull.end, b.end);
			hull.low = (std::min)(hull.low, b.low);
			hull.high = (std::max)(hull.high, b.high);
		}
		const auto began = std::chrono::steady_clock::now();
		//the hull carries Project's margin, the rays read the body inside it and Project puts the margin back round each slice
		const float low = hull.low + Lanes::kMargin, high = hull.high - Lanes::kMargin;
		const float begin = hull.begin + Lanes::kMargin, end = hull.end - Lanes::kMargin;
		const float from = (std::max)(0.0f, begin - kPad), to = (std::min)(lanes.length, end + kPad);
		const uint32_t samples = (std::min)(kMaxSamples, (std::max)(1u, uint32_t(std::ceil((high - low) / kStep))));
		const float step = (high - low) / samples;
		float entry[kMaxSamples], exit[kMaxSamples];
		bool covered[kMaxSamples] = {};
		uint32_t rays = 0, probes = 0;
		const UInt32 filter = VehicleFilterInfo(nullptr, LAYER_LINEOFSIGHT);
		const uint32_t legs = Pieces(to - from);
		static std::vector<float> grounds;
		grounds.assign(samples * (legs + 1), 0.0f);
		float highest = -Lanes::kFar;
		for (uint32_t k = 0; k < samples; ++k) {
			float across = low + step * (k + .5f);
			float* ground = &grounds[k * (legs + 1)];
			for (uint32_t i = 0; i <= legs; ++i) {
				ground[i] = Ground(lanes, from + (to - from) * i / legs, across, filter, probes);
				highest = (std::max)(highest, ground[i]);
			}
			entry[k] = end;
			exit[k] = begin;
			for (float height : kHeights) {
				float at = 0;
				Ray forward = Trace(lanes, across, from, to, height, print.ref, ground, false, at, rays);
				if (forward == Ray::Failed) return false;
				if (forward == Ray::Miss) continue;
				covered[k] = true;
				//a ray held up by something else cannot see the static, it stands where its box says
				if (forward == Ray::Blocked) {
					entry[k] = begin;
					exit[k] = end;
					continue;
				}
				entry[k] = (std::min)(entry[k], at);
				Ray backward = Trace(lanes, across, to, from, height, print.ref, ground, true, at, rays);
				if (backward == Ray::Failed) return false;
				exit[k] = (std::max)(exit[k], backward == Ray::Hit ? at : end);
			}
		}
		char text[512];
		int length = 0;
		text[0] = 0;
		for (uint32_t k = 0; k < samples;) {
			if (!covered[k]) {
				++k;
				continue;
			}
			uint32_t last = k;
			float alongLow = entry[k], alongHigh = exit[k];
			while (last + 1 < samples && covered[last + 1]) {
				++last;
				alongLow = (std::min)(alongLow, entry[last]);
				alongHigh = (std::max)(alongHigh, exit[last]);
			}
			float acrossLow = low + step * k, acrossHigh = low + step * (last + 1);
			//a slice is a straight box, so a long one is cut into runs the road is straight over, each the chord of its
			//run at its own across, shorter inside a bend and longer outside it as the lane there is
			float span = (std::max)(0.0f, alongHigh - alongLow);
			uint32_t pieces = (std::max)(1u, uint32_t(std::ceil(span / kSegment)));
			for (uint32_t q = 0; q < pieces; ++q) {
				float a0 = alongLow + span * q / pieces, a1 = alongLow + span * (q + 1) / pieces;
				float across = (acrossLow + acrossHigh) * .5f;
				Lanes::Point pa = Lanes::Place(lanes, a0, across), pb = Lanes::Place(lanes, a1, across);
				float dx = pb.x - pa.x, dy = pb.y - pa.y, chord = std::hypot(dx, dy);
				//its local x across the road and y along it
				Lanes::Footprint slice = print;
				slice.x = (pa.x + pb.x) * .5f;
				slice.y = (pa.y + pb.y) * .5f;
				slice.yaw = chord > 1 ? std::atan2(dx, dy) : Lanes::At(lanes, (a0 + a1) * .5f).heading;
				slice.minX = -(acrossHigh - acrossLow) * .5f;
				slice.maxX = -slice.minX;
				slice.minY = -chord * .5f;
				slice.maxY = -slice.minY;
				out.push_back(slice);
				if (length >= 0 && length < (int)sizeof text)
					length += snprintf(text + length, sizeof text - length, " across %.0f to %.0f along %.0f to %.0f,", acrossLow, acrossHigh, a0, a1);
			}
			k = last + 1;
		}
		//a static every ray missed whose top stands between what is driven over and the highest ray slipped them, its box stands
		const float tall = print.z + print.maxZ - highest;
		const bool boxed = out.empty() && tall > Lanes::kStep && tall <= kHeights[2];
		if (boxed) out.push_back(print);
		float micros = std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - began).count();
		form = LookupForm(print.ref);
		TESForm* base = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form)->baseForm : nullptr;
		const char* editorID = base ? base->GetEditorID() : nullptr;
		char id[16];
		snprintf(id, sizeof id, "%08X", base ? base->refID : 0);
		Log("lanes: %s sliced %08X %s by %u rays and %u ground probes in %.0f us, its box across %.0f to %.0f along %.0f to %.0f, %.0f tall, %u solid:%s",
			PatrolRoads::RoadName(road), print.ref, editorID && *editorID ? editorID : id, rays, probes, micros, low, high, begin, end, tall,
			uint32_t(out.size()), boxed ? " its rays missed it, its box stands" : out.empty() ? " it blocks nothing"
																							  : text);
		return true;
	}
}
