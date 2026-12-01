#pragma once
#include "RoadOverlay.h"
#include <cstring>

//stretches of a road too narrow for the two ways to pass, baked or made by blockers, each with a hold point short of
//either end where a body waits clear of it. one way holds a stretch at a time: the first to arrive takes the lease, rides
//behind it go through on its ticket, already inside goes on, and the lease is void when its holder makes no progress
namespace Lanes {
	//a waiting body's nose stops this short of the stretch: a standing gap plus the run in over which the lanes close on the
	//single file line, so a ride leaving the stretch still on that line passes the one waiting on its own side
	constexpr float kHoldClear = 450.0f; //a hold point stands this far clear of the stretch, and further by the lane's return where a narrow half moved it
	constexpr float kHoldZone = 300.0f; //a body stood within this of its hold point is waiting there
	constexpr float kWaitLength = 460.0f; //the longest body that waits at a hold point
	constexpr float kSectionMerge = 900.0f; //stretches closer than this are one: their hold points would cross. a wider pocket is two wide by construction and a passing place, met as oncoming traffic
	constexpr uint32_t kBatch = 4; //rides through on one ticket at most
	constexpr float kFairness = 30.0f; //s the other way waits before the ticket closes to newcomers
	constexpr float kLeaseIdle = 20.0f; //s the holding way makes no progress inside before the lease is void
	constexpr float kCommitReach = 600.0f; //a body this near the stretch and closing on it has committed to entering
	constexpr float kLeaseProgress = 35.0f; //along the holding way must gain through the stretch to count as progress for its lease
	constexpr float kRetreatMost = 1500.0f; //the longest reverse a body is asked for to clear a stretch, deeper in they meet as oncoming traffic
	constexpr float kSwingSingle = 200.0f; //a bend the lock cannot follow throws the inside body this far out of its lane, past which the ways cannot pass there
	constexpr float kTurnRadiusDefault = 720.0f; //the circle a ride reporting no lock steers round at a crawl, the fleet's cars
	constexpr float kLockLargest = 1265.0f; //the widest circle any ride of the fleet steers round, the trucks at 18 degrees: bend stretches are judged for it so they stand still whoever is present, 0 judges them for the widest lock present
	constexpr float kKinkRunOut = 800.0f; //the least along past such a bend over which the body thrown out is still off its lane
	constexpr float kSwingRunFactor = 1.5f; //the run a body needs to shift back by its swing is this many times the root of its lock radius times the swing, as ShiftRunMin
	constexpr float kKinkLeadIn = 300.0f; //the along before it a body is inside the stretch by, so it is judged in before it turns

	struct Narrow {
		float begin = 0, end = 0;
		bool baked = true;
		//narrow only for bodies whose lock cannot follow its bends, and the peak turn of those bends
		bool bendOnly = false;
		float bend = 0;
		//forward along where each way waits clear of it
		float hold[2] = {};
	};

	//whether a body of way 1 and one of way 0 each have a band of their own, way 1's the further left
	inline bool TwoApart(const Bands& bands, float w0, float w1)
	{
		for (uint32_t i = 0; i < bands.count; ++i) {
			if (bands.at[i].hi - bands.at[i].lo < 2 * w1 + 2 * kEdgeKeep) continue;
			for (uint32_t j = i + 1; j < bands.count; ++j)
				if (bands.at[j].hi - bands.at[j].lo >= 2 * w0 + 2 * kEdgeKeep) return true;
		}
		return false;
	}

	//whether a body of way 0 (right of the centre) and one of way 1 can stand side by side in these road frame bands
	inline bool TwoWide(const Bands& bands, float w0, float w1)
	{
		for (uint32_t i = 0; i < bands.count; ++i)
			if (bands.at[i].hi - bands.at[i].lo >= 2 * w0 + 2 * w1 + kBodyGap + 2 * kEdgeKeep) return true;
		return TwoApart(bands, w0, w1);
	}

	//how far a body steering round turnRadius at the tightest is thrown out of its lane by a bend of this turn over the
	//bend window: its lane on the inside turns round the centre line's radius less the keep right offset, and a body on a
	//wider circle through the same entry leaves that lane by the sagitta of its own arc over the turn
	inline float Swing(float turn, float turnRadius)
	{
		if (turn < 1e-3f || turnRadius <= 0) return 0;
		const float lane = (std::max)(0.0f, 2 * kBendChord / (std::min)(turn, 3.0f) - kKeepRightMax);
		return lane < turnRadius ? (turnRadius - lane) * (1 - std::cos((std::min)(turn, 3.0f))) : 0.0f;
	}

	//the along past a bend a body thrown out by this swing needs to be back in its lane: the shift back at its lock and a body's length
	inline float SwingRunOut(float swing, float turnRadius) { return (std::max)(kKinkRunOut, kSwingRunFactor * std::sqrt((std::max)(0.0f, turnRadius * swing)) + kWaitLength); }

	//how far past a stretch's end a body leaving it is back on its lane: the lane's move between inside and outside at the
	//lane's slope, nothing where the lane does not move
	inline float LaneReturn(const Road& road, float along, uint8_t direction)
	{
		const float inside = KeepRight(road, direction ? along + kCorridorSample : along - kCorridorSample, direction, road.trafficHalfWidth, Kind::Car);
		const float outside = KeepRight(road, direction ? along - kCorridorSample : along + kCorridorSample, direction, road.trafficHalfWidth, Kind::Car);
		return std::fabs(outside - inside) / kLaneSlope;
	}

	//the narrow stretches of a road for the widest body of each way present, blockers included, and the bends that throw a
	//body steering round turnRadius across the centre, none when no body present is bound by a lock
	inline void DetectNarrows(const Road& road, const std::vector<Blocker>* blockers, float w0, float w1, float turnRadius, std::vector<Narrow>& out)
	{
		out.clear();
		if (!road.ready) return;
		Bands bands, wide;
		bool open = false, kinked = false, pinched = false;
		float kinkTurn = 0, kinkPeak = 0, offLane = 0;
		Narrow run;
		//judged on the drivable width: the verge is room for a pass, not a lane two can share, so it counts only where each way
		//has a band of its own. a place no band holds even the narrower body in with the verge is shut, not single file:
		//neither way passes it, there is no turn to take
		auto shut = [&](float at) {
			FreeBands(road, blockers, at, kVergeRoom, wide);
			for (uint32_t i = 0; i < wide.count; ++i)
				if (wide.at[i].hi - wide.at[i].lo >= 2 * (std::min)(w0, w1)) return false;
			return true;
		};
		for (float along = 0;; along += kCorridorSample) {
			float at = (std::min)(road.length, along);
			FreeBands(road, blockers, at, 0, bands);
			const float bend = Bend(road, at);
			const bool kink = Swing(std::fabs(bend), turnRadius) > kSwingSingle;
			const bool pinch = !TwoWide(bands, w0, w1) && !shut(at) && !TwoApart(wide, w0, w1);
			bool narrow = kink || pinch;
			if (narrow && !open) {
				open = true;
				kinked = pinched = false;
				kinkTurn = kinkPeak = offLane = 0;
				run.begin = at;
			}
			//the single file line is the across nearest the centre a lone body passes at, and a body leaving it is off its lane
			//by as much as the line lies from it
			if (pinch) {
				const float least = (std::min)(w0, w1);
				float line = kFar;
				for (uint32_t i = 0; i < wide.count; ++i) {
					if (wide.at[i].hi - wide.at[i].lo < 2 * least) continue;
					const float c = (std::max)(wide.at[i].lo + least, (std::min)(wide.at[i].hi - least, 0.0f));
					if (std::fabs(c) < std::fabs(line)) line = c;
				}
				if (line < kFar)
					for (uint8_t d = 0; d < 2; ++d)
						offLane = (std::max)(offLane, std::fabs(line - OwnAcross(d, KeepRight(road, at, d, d ? w1 : w0, Kind::Car))));
			}
			kinked = kinked || (open && kink);
			pinched = pinched || (open && pinch);
			if (open && kink) {
				kinkTurn += bend;
				kinkPeak = (std::max)(kinkPeak, std::fabs(bend));
			}
			if ((!narrow || at >= road.length) && open) {
				//a pinch one sample long is still a stretch a sample long
				run.end = (std::max)(run.begin + kCorridorSample, narrow ? at : at - kCorridorSample);
				run.baked = kinked;
				run.bendOnly = kinked && !pinched;
				run.bend = kinkPeak;
				//the way turning right is on the inside and is thrown out across the centre as it leaves the bend: the forward
				//way on a clockwise bend, so the stretch runs on past it there, the other way on an anticlockwise one
				if (kinked) {
					const float runOut = SwingRunOut(Swing(kinkPeak, turnRadius), turnRadius);
					run.begin = (std::max)(0.0f, run.begin - (kinkTurn > 0 ? kKinkLeadIn : runOut));
					run.end = (std::min)(road.length, run.end + (kinkTurn > 0 ? runOut : kKinkLeadIn));
				}
				//a body is in the stretch while it moves between its lane and the single file line, at the lane's slope
				if (pinched) {
					run.begin = (std::max)(0.0f, run.begin - offLane / kLaneSlope);
					run.end = (std::min)(road.length, run.end + offLane / kLaneSlope);
				}
				if (!out.empty() && run.begin - out.back().end < kSectionMerge) {
					out.back().end = (std::max)(out.back().end, run.end);
					out.back().baked = out.back().baked || kinked;
					out.back().bendOnly = out.back().bendOnly && run.bendOnly;
					out.back().bend = (std::max)(out.back().bend, run.bend);
				} else out.push_back(run);
				open = false;
			}
			if (at >= road.length) break;
		}
		for (Narrow& n : out) {
			FreeBands(road, nullptr, (n.begin + n.end) * .5f, 0, bands);
			n.baked = n.baked || !TwoWide(bands, w0, w1);
			n.hold[0] = (std::max)(0.0f, n.begin - kHoldClear - LaneReturn(road, n.begin, 1));
			n.hold[1] = (std::min)(road.length, n.end + kHoldClear + LaneReturn(road, n.end, 0));
		}
	}

	//the line the two ways keep either side of, road frame, every kCorridorSample of forward along: the centre line, except where
	//one way has no room on its side of it and a band the other way also has holds both bodies side by side with the verge,
	//where it stands in that band so each keeps its side, eased along at the lane's slope. w0 and w1 are the widest body of each
	//way present, the centre line throughout when either way has none
	inline void Divide(const Road& road, const std::vector<Blocker>* blockers, float w0, float w1, std::vector<float>& out)
	{
		const uint32_t count = road.ready ? uint32_t(road.length / kCorridorSample) + 1 : 0;
		out.assign(count, 0.0f);
		if (!count || !blockers || blockers->empty() || !(w0 > 0) || !(w1 > 0)) return;
		Bands bands;
		auto room = [](float lo, float hi, float w) {
			return hi - lo >= 2 * w + 2 * kEdgeKeep;
		};
		auto raw = [&](float at) {
			FreeBands(road, blockers, at, kVergeRoom, bands);
			bool fits[2] = {false, false};
			for (uint32_t i = 0; i < bands.count; ++i) {
				fits[0] = fits[0] || room((std::max)(bands.at[i].lo, kCentreKeep), bands.at[i].hi, w0);
				fits[1] = fits[1] || room(bands.at[i].lo, (std::min)(bands.at[i].hi, -kCentreKeep), w1);
			}
			if (fits[0] == fits[1]) return 0.0f;
			float best = 0, nearest = kFar;
			for (uint32_t i = 0; i < bands.count; ++i) {
				const Band& b = bands.at[i];
				if (fits[0] ? !room((std::max)(b.lo, kCentreKeep), b.hi, w0) : !room(b.lo, (std::min)(b.hi, -kCentreKeep), w1)) continue;
				const float lowest = b.lo + kEdgeKeep + 2 * w1 + kBodyGap * .5f, highest = b.hi - kEdgeKeep - 2 * w0 - kBodyGap * .5f;
				if (lowest > highest) continue;
				const float at = (lowest + highest) * .5f;
				if (std::fabs(at) < nearest) {
					nearest = std::fabs(at);
					best = at;
				}
			}
			return best;
		};
		thread_local std::vector<uint8_t> done;
		done.assign(count, 0);
		for (const Blocker& b : *blockers)
			for (uint32_t k = uint32_t((std::max)(0.0f, (std::min)(float(count - 1), (b.begin - kCorridorSample) / kCorridorSample)));
				k < count && k * kCorridorSample <= b.end + kCorridorSample; ++k)
				if (!done[k]) {
					done[k] = 1;
					out[k] = raw((std::min)(road.length, k * kCorridorSample));
				}
		const float ease = kLaneSlope * kCorridorSample;
		thread_local std::vector<float> right, left;
		right.assign(count, 0.0f);
		left.assign(count, 0.0f);
		for (uint32_t k = 0; k < count; ++k) {
			right[k] = (std::max)(0.0f, out[k]);
			left[k] = (std::max)(0.0f, -out[k]);
		}
		for (uint32_t k = 1; k < count; ++k) {
			right[k] = (std::max)(right[k], right[k - 1] - ease);
			left[k] = (std::max)(left[k], left[k - 1] - ease);
		}
		for (uint32_t k = count - 1; k-- > 0;) {
			right[k] = (std::max)(right[k], right[k + 1] - ease);
			left[k] = (std::max)(left[k], left[k + 1] - ease);
		}
		for (uint32_t k = 0; k < count; ++k) out[k] = right[k] >= left[k] ? right[k] : -left[k];
	}

	//the divider's own across for way d at a forward along
	inline float DividerAt(const std::vector<float>& divider, float along, uint8_t direction)
	{
		if (divider.empty()) return 0;
		const float k = (std::max)(0.0f, (std::min)(float(divider.size() - 1), along / kCorridorSample));
		const uint32_t i = (std::min)(uint32_t(k), uint32_t(divider.size() - 1)), j = (std::min)(i + 1, uint32_t(divider.size() - 1));
		return OwnAcross(direction, divider[i] + (divider[j] - divider[i]) * (k - float(i)));
	}

	inline bool SameBits(float a, float b) { return !std::memcmp(&a, &b, sizeof a); }
	inline bool SameBits(const Point& a, const Point& b) { return SameBits(a.x, b.x) && SameBits(a.y, b.y) && SameBits(a.z, b.z); }
	inline bool SameBits(const Span& a, const Span& b) { return SameBits(a.begin, b.begin) && SameBits(a.end, b.end); }

	inline bool SameBits(const Node& a, const Node& b)
	{
		return SameBits(a.point, b.point) && SameBits(a.left, b.left) && SameBits(a.right, b.right) && SameBits(a.pavedLeft, b.pavedLeft)
			&& SameBits(a.pavedRight, b.pavedRight) && SameBits(a.heightTolerance, b.heightTolerance) && SameBits(a.speedLimit, b.speedLimit) && a.passing == b.passing;
	}

	inline bool SameBits(const Blocker& a, const Blocker& b)
	{
		return SameBits(a.begin, b.begin) && SameBits(a.end, b.end) && SameBits(a.low, b.low) && SameBits(a.high, b.high) && a.ref == b.ref && a.kind == b.kind;
	}

	template<class T>
	inline bool SameBits(const std::vector<T>& a, const std::vector<T>& b)
	{
		if (a.size() != b.size()) return false;
		for (size_t i = 0; i < a.size(); ++i)
			if (!SameBits(a[i], b[i])) return false;
		return true;
	}

	inline bool SameBits(const Road& a, const Road& b)
	{
		return a.ready == b.ready && SameBits(a.length, b.length) && SameBits(a.trafficHalfWidth, b.trafficHalfWidth) && SameBits(a.nodes, b.nodes)
			&& SameBits(a.along, b.along) && SameBits(a.narrow, b.narrow) && SameBits(a.bend, b.bend);
	}

	//a road's narrows and the inputs they were detected from, which are all DetectNarrows reads
	struct RoadNarrows {
		Road road;
		std::vector<Blocker> blockers;
		float w0 = 0, w1 = 0, turnRadius = 0;
		bool valid = false;
		uint32_t detections = 0;
		std::vector<Narrow> narrows;
		//the divider, the detection and the present widths it was made for
		std::vector<float> divider;
		uint32_t divided = ~0u;
		float dw0 = -1, dw1 = -1;
	};

	//a road's narrows, detected again only when an input differs bit for bit from those the kept ones were detected from.
	//no blockers and an empty list detect alike
	inline const std::vector<Narrow>& Narrows(RoadNarrows& kept, const Road& road, const std::vector<Blocker>* blockers, float w0, float w1, float turnRadius)
	{
		const std::vector<Blocker> none;
		const std::vector<Blocker>& on = blockers ? *blockers : none;
		if (kept.valid && SameBits(kept.w0, w0) && SameBits(kept.w1, w1) && SameBits(kept.turnRadius, turnRadius) && SameBits(kept.blockers, on)
			&& SameBits(kept.road, road))
			return kept.narrows;
		DetectNarrows(road, blockers, w0, w1, turnRadius, kept.narrows);
		kept.road = road;
		kept.blockers = on;
		kept.w0 = w0;
		kept.w1 = w1;
		kept.turnRadius = turnRadius;
		kept.valid = true;
		++kept.detections;
		return kept.narrows;
	}

	//a road's divider for the widest body of each way present, made again when its narrows were detected again or a width
	//differs, so it is asked for after Narrows on the same inputs
	inline const std::vector<float>& Divider(RoadNarrows& kept, const Road& road, const std::vector<Blocker>* blockers, float w0, float w1)
	{
		if (kept.divided == kept.detections && SameBits(kept.dw0, w0) && SameBits(kept.dw1, w1)) return kept.divider;
		Divide(road, blockers, w0, w1, kept.divider);
		kept.divided = kept.detections;
		kept.dw0 = w0;
		kept.dw1 = w1;
		return kept.divider;
	}

	//whether a body is thrown across the centre in a stretch: every body in a width narrow, in a stretch narrow only by its
	//bends those whose lock cannot follow them, never a horse or a bike
	inline bool Swings(const Section& s, const Ride& ride)
	{
		if (!s.bendOnly) return true;
		if (ride.kind == Kind::Bike || ride.kind == Kind::Horse) return false;
		return Swing(s.bend, ride.turnRadius > 0 ? ride.turnRadius : kTurnRadiusDefault) > kSwingSingle;
	}

	//the state's sections of one road brought to this frame's narrows, lease state carried where a stretch persists
	inline void ReconcileSections(State& state, uint32_t roadIndex, const std::vector<Narrow>& narrows)
	{
		const uint32_t roadId = roadIndex;
		static thread_local std::vector<Section> kept;
		kept.clear();
		for (const Section& s : state.sections)
			if (s.road != roadId) kept.push_back(s);
		for (const Narrow& n : narrows) {
			Section fresh;
			const Section* was = nullptr;
			for (const Section& s : state.sections)
				if (s.road == roadId && s.begin <= n.end && s.end >= n.begin && (!was || std::fabs(s.begin - n.begin) < std::fabs(was->begin - n.begin))) was = &s;
			Section s = was ? *was : fresh;
			if (!was) s.id = state.nextSection++;
			s.road = roadId;
			s.begin = n.begin;
			s.end = n.end;
			s.baked = n.baked;
			s.bendOnly = n.bendOnly;
			s.bend = n.bend;
			s.hold[0] = n.hold[0];
			s.hold[1] = n.hold[1];
			kept.push_back(s);
		}
		state.sections.swap(kept);
	}

	//a body's progress inside the stretch is movement along its way
	inline bool Progressing(const Body& b) { return std::fabs(b.ride->speed) >= kStaticSpeed; }

	//occupancy, waiting and the lease of every section on a road from this frame's bodies
	inline void UpdateLeases(State& state, uint32_t road, const std::vector<Body>& bodies, float dt)
	{
		for (Section& s : state.sections) {
			if (s.road != road) continue;
			uint8_t wasInside[2] = {s.swinging[0], s.swinging[1]};
			s.inside[0] = s.inside[1] = 0;
			s.swinging[0] = s.swinging[1] = 0;
			uint32_t first[2] = {0, 0};
			float firstAt[2] = {kFar, kFar};
			bool progressing[2] = {false, false}, waiting[2] = {false, false};
			//a body near the stretch and short of it has committed to entering it, the lease is its way's before it is inside,
			//whether it is rolling or stood waiting for a line. a way with nobody moving toward or through the stretch is idle
			uint32_t committed[2] = {0, 0};
			float committedAt[2] = {kFar, kFar};
			bool approaching[2] = {false, false};
			for (const Body& b : bodies) {
				const uint8_t d = b.direction;
				const bool swings = Swings(s, *b.ride);
				//inside by its centre: a body stood across a boundary, in a queue at the next stretch's hold, neither holds the
				//stretch nor shuts it, the stretch's narrow is never at its boundary
				if (b.along >= s.begin && b.along <= s.end) {
					if (s.inside[d] < 255) ++s.inside[d];
					if (!swings) continue;
					if (s.swinging[d] < 255) ++s.swinging[d];
					progressing[d] = progressing[d] || Progressing(b);
					//the first inside is the one furthest through
					float through = d ? s.end - b.s0 : b.s1 - s.begin;
					if (-through < firstAt[d]) {
						firstAt[d] = -through;
						first[d] = b.ride->id;
					}
					continue;
				}
				//a body that does not swing in the stretch neither takes its lease nor commits to it
				if (!swings) continue;
				bool still = std::fabs(b.ride->speed) < kStaticSpeed;
				if (d == 0 && still && b.s1 <= s.begin && b.s1 >= s.hold[0] - kHoldZone) waiting[0] = true;
				if (d == 1 && still && b.s0 >= s.end && b.s0 <= s.hold[1] + kHoldZone) waiting[1] = true;
				//by its centre, as inside is counted, so a body whose nose is already in the stretch is still short of it
				float approach = d ? b.along - s.end : s.begin - b.along;
				bool closing = d ? b.forwardSpeed < -kStaticSpeed : b.forwardSpeed > kStaticSpeed;
				//measured less what it needs to stop in, so the body that can no longer stop short of the stretch is the nearer
				const float closingSpeed = d ? -b.forwardSpeed : b.forwardSpeed;
				const float stopping = closingSpeed > 0 ? closingSpeed * closingSpeed / (2 * (std::max)(.5f, b.ride->braking)) * kUnitsPerMetre : 0.0f;
				//committed when closing on the stretch within the reach, or already unable to stop short of its hold point. a body
				//stood at its hold point is waiting, not committed, or its way would hold the lease while nobody enters
				const float toHold = d ? b.s0 - s.hold[1] : s.hold[0] - b.s1;
				const bool committing = closing && (toHold + kHoldClear <= kCommitReach || toHold < stopping);
				if (approach >= 0 && committing && approach - stopping < committedAt[d]) {
					committedAt[d] = approach - stopping;
					committed[d] = b.ride->id;
				}
				if (approach >= 0 && committing && closing) approaching[d] = true;
			}
			for (uint8_t d = 0; d < 2; ++d) s.waiting[d] = waiting[d] ? s.waiting[d] + dt : 0.0f;
			//both ways inside among the bodies the stretch is single file for, a swinger meeting a body it passes is no conflict
			s.conflict = s.bendOnly ? (s.swinging[0] && s.swinging[1]) : (s.inside[0] && s.inside[1]);
			//the lapsed ride is forgiven once it closes on the stretch again, or is gone
			if (s.lapsedRide) {
				bool present = false, closing = false;
				for (const Body& b : bodies)
					if (b.ride->id == s.lapsedRide) {
						present = true;
						const float fwd = b.direction ? -b.forwardSpeed : b.forwardSpeed;
						closing = fwd > kStaticSpeed;
					}
				if (!present || closing) s.lapsedRide = 0;
			}
			if (s.held == 2) {
				for (uint8_t d = 0; d < 2; ++d)
					if (s.swinging[d] && !s.inside[1 - d]) {
						s.held = d;
						s.grantee = first[d];
						s.admitted = s.swinging[d];
						s.idle = 0;
						s.advanced = 0;
						s.lapsedRide = 0;
					}
				//nobody inside: the nearer committed way takes it, a way that let its lease lapse only once it closes again
				bool may[2] = {committed[0] && committed[0] != s.lapsedRide, committed[1] && committed[1] != s.lapsedRide};
				if (s.held == 2 && !s.swinging[0] && !s.swinging[1] && (may[0] || may[1])) {
					uint8_t d = may[0] && may[1] ? (committedAt[0] <= committedAt[1] ? 0 : 1) : may[0] ? 0
																									   : 1;
					s.held = d;
					s.grantee = committed[d];
					s.admitted = 0;
					s.idle = 0;
					s.advanced = 0;
					s.lapsedRide = 0;
				}
			} else {
				const uint8_t d = s.held;
				if (s.swinging[d] > wasInside[d]) s.admitted += s.swinging[d] - wasInside[d];
				//released when its way has no swinging body inside and none committed to entering, or none inside once its ticket
				//is closed, by the batch or by the other way's wait, since those committed may not enter and would hold it for ever
				if (!s.swinging[d] && (!committed[d] || s.admitted >= kBatch || s.waiting[1 - d] >= kFairness)) {
					s.held = 2;
					s.grantee = 0;
					s.admitted = 0;
					s.idle = 0;
					s.advanced = 0;
				} else {
					//progress is road gained through the stretch, a body creeping back and forth inside gains none
					const float through = s.swinging[d] ? -firstAt[d] : 0.0f;
					const bool gained = through >= s.advanced + kLeaseProgress;
					if (gained) s.advanced = through;
					s.idle = gained || approaching[d] ? 0.0f : s.idle + dt;
					if (s.idle >= kLeaseIdle) {
						s.held = 2;
						s.grantee = 0;
						s.admitted = 0;
						s.idle = 0;
						s.advanced = 0;
						s.lapsedRide = s.grantee;
					}
				}
			}
			//both inside: the one with the shorter reverse to its hold point backs out, a combination never does
			s.retreat = 0;
			if (s.conflict) {
				float best = kFar;
				for (const Body& b : bodies) {
					if (!(b.s0 < s.end && b.s1 > s.begin)) continue;
					if (b.ride->kind == Kind::Combination || (s.bendOnly && !Swings(s, *b.ride))) continue;
					//one whose retreat stalled against something behind leaves the backing to the other
					if (b.state && b.state->retreatFailed) continue;
					float back = b.direction ? s.hold[1] - b.s0 : b.s1 - s.hold[0];
					if (back > kRetreatMost) continue;
					if (back < best || (back == best && b.ride->id < s.retreat)) {
						best = back;
						s.retreat = b.ride->id;
					}
				}
			}
		}
	}

	//whether a ride of way d may enter the stretch now: nobody of the other way inside, the other way not holding it, and
	//with both ways waiting the one that has waited longer goes first. on the holder's ticket while the batch is open and
	//the other way has not waited too long
	inline bool MayEnter(const Section& s, uint8_t d, bool swings)
	{
		const uint8_t other = uint8_t(1 - d);
		//a body the stretch is wide enough for passes unless a body it is not wide enough for holds it from the other way
		if (!swings) return !s.swinging[other] && s.held != other;
		if (s.inside[other] || s.held == other) return false;
		if (s.held == 2) return !(s.waiting[other] > s.waiting[d] + .5f || (std::fabs(s.waiting[other] - s.waiting[d]) <= .5f && s.waiting[other] > 0 && d == 1));
		return s.admitted < kBatch && s.waiting[other] < kFairness;
	}

	//the section of a road a forward along range runs into, or null
	inline const Section* SectionAhead(const State& state, uint32_t road, float from, float to)
	{
		const Section* best = nullptr;
		for (const Section& s : state.sections)
			if (s.road == road && s.end > (std::min)(from, to) && s.begin < (std::max)(from, to) && (!best || std::fabs(s.begin - from) < std::fabs(best->begin - from)))
				best = &s;
		return best;
	}
}
