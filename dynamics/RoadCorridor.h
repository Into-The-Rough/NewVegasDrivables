#pragma once
#include "src/LaneTraffic.h"
#include <algorithm>
#include <cmath>
#include <vector>

//the road as a ride sees it: at any forward along, the free bands across after the blockers, the drivable edges with the
//verge beyond them, and the keep right line of each way. own frame: along runs the ride's way, across is positive toward
//its own kerb
namespace Lanes {
	constexpr float kBodyGap = 10.0f; //between two bodies passing
	constexpr float kBrush = 5.0f; //of a static's margin a body may brush before it is in the way, and the slack a line keeps inside its band
	constexpr float kEdgeKeep = 15.0f; //a body keeps this from the drivable edge
	constexpr float kVergeRoom = kVerge; //beyond the drivable edge a body may use to pass or to wait, as far as statics are projected
	constexpr float kCentreKeep = 10.0f; //a body keeping right stays this clear of the centre line
	constexpr float kKeepRightMax = 250.0f; //a body keeps right no further than this from the centre line
	constexpr float kLaneShare = .5f; //of its own paved half out a wheeled body keeps right, its middle
	constexpr float kHorseLaneShare = .375f; //of its own paved half out a horse keeps right, 96 on a standard 256 half
	constexpr float kLaneSlope = .3f; //across per unit along the lane itself moves at most where the road's reach jumps, what a body following it can hold
	constexpr float kCorridorSample = 50.0f; //forward along between samples
	constexpr float kTrackingYaw = .3f; //radians a moving body swings off its way tracking a line, within its width as the lanes see it
	constexpr uint32_t kMaxBands = 24;

	struct Band {
		float lo = 0, hi = 0;
	};

	//a ride's own along once it stands clear of every blocker on its half that begins within reach of where it was put,
	//each step lands it past one blocker, so it ends at the road's end at the latest
	inline float PastBlockers(const Road& road, uint8_t direction, const std::vector<Blocker>& blockers, float own, float reach, float clear)
	{
		const float limit = own + reach;
		for (bool moved = true; moved && own < road.length;) {
			moved = false;
			for (const Blocker& k : blockers) {
				const float b0 = Own(road, direction, direction ? k.end : k.begin), b1 = Own(road, direction, direction ? k.begin : k.end);
				const bool myHalf = direction ? k.low < -kCentreKeep : k.high > kCentreKeep;
				if (!myHalf || b0 > limit || !(b0 - clear <= own && own < b1 + clear)) continue;
				own = (std::min)(road.length, b1 + clear);
				moved = true;
			}
		}
		return own;
	}

	//disjoint across intervals in ascending order
	struct Bands {
		Band at[kMaxBands];
		uint32_t count = 0;

		void Clear() { count = 0; }

		void Add(float lo, float hi)
		{
			if (!(hi > lo) || count == kMaxBands) return;
			uint32_t i = 0;
			while (i < count && at[i].lo < lo) ++i;
			for (uint32_t j = count; j > i; --j) at[j] = at[j - 1];
			at[i] = {lo, hi};
			++count;
		}

		void Subtract(float lo, float hi)
		{
			if (!(hi > lo)) return;
			Bands out;
			for (uint32_t i = 0; i < count; ++i) {
				const Band& b = at[i];
				if (hi <= b.lo || lo >= b.hi) {
					out.Add(b.lo, b.hi);
					continue;
				}
				if (lo > b.lo) out.Add(b.lo, lo);
				if (hi < b.hi) out.Add(hi, b.hi);
			}
			*this = out;
		}

		//the band holding [lo, hi] whole, or null
		const Band* Holding(float lo, float hi) const
		{
			for (uint32_t i = 0; i < count; ++i)
				if (at[i].lo <= lo && at[i].hi >= hi) return &at[i];
			return nullptr;
		}

		//the band a body of half width w centred nearest to across can stand in, its centre placed inside, or null
		const Band* Fit(float across, float w, float& centre) const
		{
			const Band* best = nullptr;
			float gap = kFar;
			for (uint32_t i = 0; i < count; ++i) {
				if (at[i].hi - at[i].lo < 2 * w) continue;
				float c = (std::max)(at[i].lo + w, (std::min)(at[i].hi - w, across));
				float d = std::fabs(c - across);
				if (d < gap) {
					gap = d;
					best = &at[i];
					centre = c;
				}
			}
			return best;
		}

		//every band mirrored, for the other way's frame
		Bands Mirrored() const
		{
			Bands out;
			for (uint32_t i = 0; i < count; ++i) out.Add(-at[i].hi, -at[i].lo);
			return out;
		}
	};

	inline float OwnAcross(uint8_t direction, float across) { return direction ? -across : across; }

	//the drivable edges at a forward along: the kerb of way d and the opposite edge, both positive distances
	inline void Edges(const Road& road, float along, uint8_t direction, float& kerb, float& opposite)
	{
		Station st = At(road, along);
		kerb = direction ? st.left : st.right;
		opposite = direction ? st.right : st.left;
	}

	//the free bands across the road at a forward along in the road frame: the drivable edges plus verge units of verge either
	//side, the blockers covering this along taken out. blockers carry Project's margin already
	//reach is how far along either side of the place a body centred there extends, so what it would stand beside counts, and
	//shrink how much of each blocker's margin is given up
	inline void FreeBands(const Road& road, const std::vector<Blocker>* blockers, float along, float verge, Bands& out, float reach = 0, float shrink = 0)
	{
		out.Clear();
		Station st = At(road, along);
		out.Add(-(st.left + verge), st.right + verge);
		if (!blockers) return;
		for (const Blocker& b : *blockers)
			if (b.begin <= along + reach && b.end >= along - reach) out.Subtract(b.low + shrink, b.high - shrink);
	}

	//the same in a way's own frame
	inline void OwnFreeBands(const Road& road, const std::vector<Blocker>* blockers, float along, uint8_t direction, float verge, Bands& out, float reach = 0,
		float shrink = 0)
	{
		FreeBands(road, blockers, along, verge, out, reach, shrink);
		if (direction) out = out.Mirrored();
	}

	//where a body of half width w keeps right on way d at a forward along, own frame: its kind's share of its own paved half
	//out and no further than kKeepRightMax from the centre line, the body kEdgeKeep inside the paved edge, hugging that edge
	//where the half is narrow
	inline float KeepRight(const Road& road, float along, uint8_t direction, float w, Kind kind)
	{
		const Station st = At(road, along);
		const float paved = direction ? st.pavedLeft : st.pavedRight;
		const float outer = paved - kEdgeKeep - w; //furthest right the body's centre may sit
		const float share = kind == Kind::Horse ? kHorseLaneShare : kLaneShare;
		if (paved >= 2 * w + kEdgeKeep + kCentreKeep) return (std::max)(w + kCentreKeep, (std::min)((std::min)(paved * share, kKeepRightMax), outer));
		//a narrow half: as far right as the paved edge allows, over the centre by what it must
		return outer;
	}

	//where a body keeps right a fixed way out from the centre line however wide the ground beside its road, own frame: lane out, the body kEdgeKeep
	//inside the road's edge, hugging that edge where the half is narrow
	inline float LaneRight(const Road& road, float along, uint8_t direction, float w, float lane)
	{
		const Station st = At(road, along);
		const float kerb = direction ? st.left : st.right, outer = kerb - kEdgeKeep - w;
		return kerb >= 2 * w + kEdgeKeep + kCentreKeep ? (std::min)((std::max)(w + kCentreKeep, lane), outer) : outer;
	}

	//rise per unit along at a forward along, positive climbing the forward way
	inline float Grade(const Road& road, float along)
	{
		float a = (std::max)(0.0f, along - 100.0f), b = (std::min)(road.length, along + 100.0f);
		if (b - a < 1) return 0;
		return (At(road, b).centre.z - At(road, a).centre.z) / (b - a);
	}

	//a body's half width as it stands on the road: wider when turned across its way. its way is the chord of the road under
	//its own length, so a long body following a bend tighter than itself is not read as askew by the tangent at its middle
	inline float StandingWidth(const Ride& r, const Road& road, float slack = kTrackingYaw)
	{
		float tangent = At(road, r.along).heading;
		Point tail = Place(road, (std::max)(0.0f, r.along - (r.direction ? r.front : r.rear)), r.across);
		Point nose = Place(road, (std::min)(road.length, r.along + (r.direction ? r.rear : r.front)), r.across);
		float dx = nose.x - tail.x, dy = nose.y - tail.y;
		float chord = std::hypot(dx, dy) > 1 ? std::atan2(dx, dy) : tangent;
		float yaw = std::remainder(r.yaw + (tangent - chord), 2 * 3.14159265358979f);
		float overhang = (std::max)(0.0f, std::fabs(std::sin(yaw)) - std::sin(slack));
		return r.halfWidth + (std::max)(r.front, r.rear) * overhang;
	}
}
