#include "LaneRoad.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <unordered_map>

namespace Lanes {
	namespace {
		constexpr float kPi = 3.14159265358979f;
		constexpr float kMinLeg = 10.0f, kMaxLeg = 500.0f;
		constexpr uint32_t kMaxNodes = 8192;
		constexpr float kSmoothWindow = 100.0f; //the centre line is averaged over this much either side
		constexpr uint32_t kMaxSmoothSegments = 64;
		constexpr float kRideLengthExtra = 150.0f; //a narrow run is padded by 2 * halfWidth plus this at each end
		constexpr float kHeightSlack = 150.0f; //over a node's heightTolerance a pose still locates
		constexpr float kLocateReach = 600.0f; //beyond the road's edge a pose still locates
		constexpr float kFindAngle = 60.0f * kPi / 180.0f;
		constexpr float kPathStep = 50.0f; //own along between a path's centre places
		constexpr uint32_t kMaxPathSamples = 512;
		constexpr float kDividerSpare = .25f; //of the room both ways leave the least the divider leaves either of them
		constexpr float kTightestTurn = 600.0f; //radius no ride follows a path more tightly than
		constexpr float kShareReach = 250.0f; //half the longest ride, what a body centred at a place may be beside //either side of a single file stretch the ways are not held to their sides
		constexpr uint32_t kMaxGaps = 12;
		constexpr float kHalfLength = 150.0f; //a ride's front and rear where a caller gives none

		//free stretches across, sorted and apart
		struct Gaps {
			uint32_t count = 0;
			float lo[kMaxGaps], hi[kMaxGaps];
		};

		void Dilate(const Gaps& in, float by, Gaps& out)
		{
			out.count = 0;
			for (uint32_t i = 0; i < in.count; ++i) {
				float a = in.lo[i] - by, b = in.hi[i] + by;
				if (out.count && a <= out.hi[out.count - 1]) out.hi[out.count - 1] = (std::max)(out.hi[out.count - 1], b);
				else {
					out.lo[out.count] = a;
					out.hi[out.count++] = b;
				}
			}
		}

		void Meet(const Gaps& a, const Gaps& b, Gaps& out)
		{
			out.count = 0;
			for (uint32_t i = 0, j = 0; i < a.count && j < b.count && out.count < kMaxGaps;) {
				float lo = (std::max)(a.lo[i], b.lo[j]), hi = (std::min)(a.hi[i], b.hi[j]);
				if (lo <= hi) {
					out.lo[out.count] = lo;
					out.hi[out.count++] = hi;
				}
				if (a.hi[i] < b.hi[j]) ++i;
				else ++j;
			}
		}

		//the place in gaps within [lo, hi] nearest want, the nearest gap edge if none lies in reach
		float Nearest(const Gaps& gaps, float want, float lo, float hi)
		{
			float best = want, distance = kFar, edge = want, miss = kFar;
			for (uint32_t i = 0; i < gaps.count; ++i) {
				float a = (std::max)(gaps.lo[i], lo), b = (std::min)(gaps.hi[i], hi);
				if (a > b) {
					//a reach rounded a hair short of a gap still takes its near edge, never the lane beyond
					float p = gaps.hi[i] < lo ? gaps.hi[i] : gaps.lo[i], d = gaps.hi[i] < lo ? lo - gaps.hi[i] : gaps.lo[i] - hi;
					if (d < miss) {
						miss = d;
						edge = p;
					}
					continue;
				}
				float p = (std::max)(a, (std::min)(b, want));
				if (std::fabs(p - want) < distance) {
					distance = std::fabs(p - want);
					best = p;
				}
			}
			return distance < kFar ? best : edge;
		}

		std::vector<uint32_t>& PathRefs()
		{
			thread_local std::vector<uint32_t> refs;
			return refs;
		}

		constexpr float kProjectWindow = 300.0f; //of along either side of a box's middle its points are measured on
		constexpr float kUnmeasuredSide = 987.0f; //a baked side at or past this was never measured
		constexpr float kUnmeasuredFallback = 300.0f; //a side with nothing measured anywhere on the road
		constexpr float kBakedVerge = 128.0f; //the bake's reach is a surface's reach and this, tools/build_patrol_roads.py kVerge
		constexpr float kOldPavedFloor = 128.0f; //a 7 or 8 column side is carriageway to its reach less kBakedVerge, never under this nor past the reach
		constexpr float kEdgeSample = 50.0f;
		constexpr uint32_t kMaxEdgeSamples = 256;
		constexpr float kProjectRun = 200.0f; //along a box's outline is measured in, a slanted box a piece per run
		constexpr float kProjectMergeAcross = 60.0f; //runs whose across agree within this are one piece
		constexpr float kHintSlack = 100.0f; //of along from the hint a pose may lie at no cost
		constexpr float kHintCost = .5f; //units of distance a unit of along past the slack costs
		constexpr uint32_t kSettle = 6; //most steps settling a located along onto the averaged centre line
		constexpr float kSettleStep = 50.0f; //most one settling step moves, far off a bend the tangent overshoots
		constexpr float kLinkStep = 50.0f;
		constexpr float kLinkFloor = 60.0f;
		constexpr float kLinkAngle = 20.0f * kPi / 180.0f;
		constexpr float kLinkRun = 400.0f;
		constexpr float kLinkWindow = 300.0f;
		constexpr float kLinkSearch = 600.0f;
		constexpr uint32_t kLinkMisses = 3; //samples a shared run may skip, a kink or a widening in one bake

		struct Vec {
			float x, y;
		};

		float Wrap(float a) { return std::remainder(a, 2 * kPi); }

		bool Usable(const Road& road) { return road.nodes.size() >= 2 && road.along.size() == road.nodes.size(); }

		uint32_t Segment(const Road& road, float along)
		{
			auto next = std::upper_bound(road.along.begin(), road.along.end(), along) - road.along.begin();
			return next < 1 ? 0 : (std::min)(uint32_t(next - 1), uint32_t(road.nodes.size() - 2));
		}

		float Fraction(const Road& road, uint32_t i, float along)
		{
			float span = road.along[i + 1] - road.along[i];
			return span > 0 ? (along - road.along[i]) / span : 0.0f;
		}

		//on segment i's straight line, past its ends too
		Point Raw(const Road& road, uint32_t i, float along)
		{
			const Point& a = road.nodes[i].point;
			const Point& b = road.nodes[i + 1].point;
			float t = Fraction(road, i, along);
			return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
		}

		void Reach(const Road& road, float along, float& left, float& right)
		{
			along = (std::max)(0.0f, (std::min)(along, road.length));
			uint32_t i = Segment(road, along);
			float t = Fraction(road, i, along);
			const Node& a = road.nodes[i];
			const Node& b = road.nodes[i + 1];
			left = a.left + (b.left - a.left) * t;
			right = a.right + (b.right - a.right) * t;
		}

		void Paved(const Road& road, float along, float& left, float& right)
		{
			along = (std::max)(0.0f, (std::min)(along, road.length));
			uint32_t i = Segment(road, along);
			float t = Fraction(road, i, along);
			const Node& a = road.nodes[i];
			const Node& b = road.nodes[i + 1];
			left = a.pavedLeft + (b.pavedLeft - a.pavedLeft) * t;
			right = a.pavedRight + (b.pavedRight - a.pavedRight) * t;
		}

		Vec Tangent(const Road& road, uint32_t i)
		{
			float dx = road.nodes[i + 1].point.x - road.nodes[i].point.x, dy = road.nodes[i + 1].point.y - road.nodes[i].point.y;
			float length = std::hypot(dx, dy);
			return length > 0 ? Vec{dx / length, dy / length} : Vec{0, 1};
		}

		float SegmentDistance(Vec p, Vec a, Vec b, float& t)
		{
			float dx = b.x - a.x, dy = b.y - a.y, length = dx * dx + dy * dy;
			t = length > 0 ? (std::max)(0.0f, (std::min)(1.0f, ((p.x - a.x) * dx + (p.y - a.y) * dy) / length)) : 0.0f;
			return std::hypot(p.x - a.x - dx * t, p.y - a.y - dy * t);
		}

		void MinReach(const Road& road, float begin, float end, float& left, float& right)
		{
			float l, r;
			Reach(road, begin, left, right);
			Reach(road, end, l, r);
			left = (std::min)(left, l);
			right = (std::min)(right, r);
			for (uint32_t i = Segment(road, begin) + 1; i < road.nodes.size() && road.along[i] < end; ++i) {
				left = (std::min)(left, road.nodes[i].left);
				right = (std::min)(right, road.nodes[i].right);
			}
		}

		//half the road one way needs beside the other at the road's traffic width
		float WayRoom(const Road& road) { return 2 * road.trafficHalfWidth + kEdge + kPassGap * .5f; }

		//the line between the two ways, nearest the centre that leaves each side its room, the centre where both do not fit
		float Divider(const Road& road, float left, float right)
		{
			float room = WayRoom(road);
			if (left + right < 2 * room) return 0;
			return (std::max)(room - left, (std::min)(0.0f, right - room));
		}

		float Lookup(const std::vector<float>& keys, const std::vector<float>& values, float key)
		{
			bool rising = keys.back() >= keys.front();
			size_t lo = 0, hi = keys.size() - 1;
			while (hi - lo > 1) {
				size_t mid = (lo + hi) / 2;
				if ((keys[mid] <= key) == rising) lo = mid;
				else hi = mid;
			}
			float span = keys[hi] - keys[lo];
			float t = span != 0 ? (key - keys[lo]) / span : 0.0f;
			t = (std::max)(0.0f, (std::min)(1.0f, t));
			return values[lo] + (values[hi] - values[lo]) * t;
		}

	}

	const char* Prepare(Road& road)
	{
		road.ready = false;
		road.along.clear();
		road.narrow.clear();
		road.length = 0;
		if (road.nodes.size() < 2 || road.nodes.size() > kMaxNodes) return "point count";
		if (!std::isfinite(road.trafficHalfWidth) || road.trafficHalfWidth <= 0 || road.trafficHalfWidth > 500) return "traffic half width";
		road.along.reserve(road.nodes.size());
		float total = 0;
		for (uint32_t i = 0; i < road.nodes.size(); ++i) {
			const Node& n = road.nodes[i];
			if (!std::isfinite(n.point.x) || !std::isfinite(n.point.y) || !std::isfinite(n.point.z) || std::fabs(n.point.x) > 1.0e7f
				|| std::fabs(n.point.y) > 1.0e7f || std::fabs(n.point.z) > 1.0e6f)
				return "invalid road point";
			if (!std::isfinite(n.left) || !std::isfinite(n.right) || n.left < 0 || n.right < 0 || n.left > 2000 || n.right > 2000
				|| n.left + n.right < 20 || !std::isfinite(n.pavedLeft) || !std::isfinite(n.pavedRight) || n.pavedLeft > 2000 || n.pavedRight > 2000)
				return "invalid road width";
			if (!std::isfinite(n.heightTolerance) || n.heightTolerance <= 0 || n.heightTolerance > 1000 || !std::isfinite(n.speedLimit)
				|| n.speedLimit <= 0 || n.speedLimit > 100)
				return "invalid road limits";
			if (i) {
				const Point& p = road.nodes[i - 1].point;
				float leg = std::hypot(n.point.x - p.x, n.point.y - p.y);
				if (!(leg >= kMinLeg && leg <= kMaxLeg)) return "point spacing";
				total += leg;
			}
			road.along.push_back(total);
		}
		for (Node& n : road.nodes) {
			if (n.pavedLeft < 0) n.pavedLeft = n.left;
			if (n.pavedRight < 0) n.pavedRight = n.right;
		}
		//a side the bake could not measure (kUnmeasuredSide) is no width at all: it takes the nearest measured value of its
		//side along the road, else its other side, so lanes and bands are not placed on ground nobody has seen. its
		//carriageway is the narrower of its measured neighbours' along the road
		for (int side = 0; side < 2; ++side) {
			auto at = [&](size_t i) -> float& {
				return side ? road.nodes[i].right : road.nodes[i].left;
			};
			auto paved = [&](size_t i) -> float& {
				return side ? road.nodes[i].pavedRight : road.nodes[i].pavedLeft;
			};
			auto other = [&](size_t i) -> float {
				return side ? road.nodes[i].left : road.nodes[i].right;
			};
			auto otherPaved = [&](size_t i) -> float {
				return side ? road.nodes[i].pavedLeft : road.nodes[i].pavedRight;
			};
			const size_t count = road.nodes.size();
			for (size_t i = 0; i < count; ++i) {
				if (at(i) < kUnmeasuredSide) continue;
				size_t back = i, on = i;
				while (back > 0 && at(back) >= kUnmeasuredSide) --back;
				while (on + 1 < count && at(on) >= kUnmeasuredSide) ++on;
				const bool haveBack = at(back) < kUnmeasuredSide, haveOn = at(on) < kUnmeasuredSide;
				float value, carriageway;
				if (haveBack && haveOn) {
					value = at(back) + (at(on) - at(back)) * float(i - back) / float(on - back);
					carriageway = (std::min)(paved(back), paved(on));
				} else if (haveBack) {
					value = at(back);
					carriageway = paved(back);
				} else if (haveOn) {
					value = at(on);
					carriageway = paved(on);
				} else {
					value = other(i) < kUnmeasuredSide ? other(i) : kUnmeasuredFallback;
					carriageway = other(i) < kUnmeasuredSide ? otherPaved(i) : value;
				}
				at(i) = value;
				paved(i) = carriageway;
			}
		}
		for (Node& n : road.nodes) {
			n.pavedLeft = (std::min)(n.pavedLeft, n.left);
			n.pavedRight = (std::min)(n.pavedRight, n.right);
		}
		road.length = total;
		const float w = road.trafficHalfWidth;
		//the two ways' lanes overlap exactly where both halves cannot have their room, Lane places them by the same divider
		const float tight = 2 * WayRoom(road);
		const float pad = 2 * w + kRideLengthExtra;
		std::vector<Span> runs;
		for (uint32_t i = 0; i + 1 < road.nodes.size(); ++i) {
			float wa = road.nodes[i].left + road.nodes[i].right, wb = road.nodes[i + 1].left + road.nodes[i + 1].right;
			if (wa >= tight && wb >= tight) continue;
			//the width runs linearly along the segment, so its narrow part is one interval
			float ta = 0, tb = 1;
			if (wa >= tight) ta = (wa - tight) / (wa - wb);
			else if (wb >= tight) tb = (wa - tight) / (wa - wb);
			float a = road.along[i] + ta * (road.along[i + 1] - road.along[i]);
			float b = road.along[i] + tb * (road.along[i + 1] - road.along[i]);
			if (!runs.empty() && a <= runs.back().end + .01f) runs.back().end = (std::max)(runs.back().end, b);
			else runs.push_back({a, b});
		}
		for (const Span& run : runs) {
			Span span{(std::max)(0.0f, run.begin - pad), (std::min)(road.length, run.end + pad)};
			if (!road.narrow.empty() && span.begin - road.narrow.back().end < kMergeGap) road.narrow.back().end = (std::max)(road.narrow.back().end, span.end);
			else road.narrow.push_back(span);
		}
		road.ready = true;
		road.bend.assign(road.nodes.size(), 0.0f);
		for (uint32_t i = 0; i < road.nodes.size(); ++i) {
			const float a = road.along[i];
			if (a < kBendChord || a + kBendChord > road.length) continue;
			road.bend[i] = Wrap(At(road, a + kBendChord).heading - At(road, a - kBendChord).heading);
		}
		return nullptr;
	}

	bool Parse(const char* text, Road& road)
	{
		road.nodes.clear();
		road.along.clear();
		road.narrow.clear();
		road.bend.clear();
		road.length = 0;
		road.ready = false;
		if (!text) return false;
		const char* p = text;
		while (*p) {
			const char* end = p;
			while (*end && *end != '\n') ++end;
			float values[10];
			uint32_t count = 0;
			const char* q = p;
			bool bad = false;
			while (q < end && *q != '#') {
				while (q < end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == ',')) ++q;
				if (q >= end || *q == '#') break;
				char* next = nullptr;
				float v = std::strtof(q, &next);
				if (next == q || next > end || count == 10) {
					bad = true;
					break;
				}
				values[count++] = v;
				q = next;
			}
			if (bad || (count && count != 7 && count != 8 && count != 10)) return false;
			if (count) {
				Node node;
				node.point = {values[0], values[1], values[2]};
				uint32_t k = 3;
				if (count == 7) node.left = node.right = values[k++];
				else {
					node.left = values[k++];
					node.right = values[k++];
				}
				node.heightTolerance = values[k++];
				node.speedLimit = values[k++];
				node.passing = values[k++] != 0;
				if (count == 10) {
					node.pavedLeft = values[k++];
					node.pavedRight = values[k];
				} else {
					node.pavedLeft = (std::min)(node.left, (std::max)(node.left - kBakedVerge, kOldPavedFloor));
					node.pavedRight = (std::min)(node.right, (std::max)(node.right - kBakedVerge, kOldPavedFloor));
				}
				road.nodes.push_back(node);
			}
			p = *end ? end + 1 : end;
		}
		return road.nodes.size() >= 2;
	}

	Station At(const Road& road, float along)
	{
		Station s;
		if (!Usable(road)) return s;
		along = (std::max)(0.0f, (std::min)(along, road.length));
		const uint32_t n = uint32_t(road.nodes.size());
		uint32_t i = Segment(road, along);
		Point point = Raw(road, i, along);
		float first = along - kSmoothWindow, last = along + kSmoothWindow;
		//accumulated about the point itself, world sized coordinates times float spans would leave visible noise
		double x = 0, y = 0;
		uint32_t j = Segment(road, first);
		float a = first;
		for (uint32_t count = 0; a < last && count < kMaxSmoothSegments; ++count) {
			float end = j + 2 < n ? (std::min)(last, road.along[j + 1]) : last;
			if (end > a) {
				Point pa = Raw(road, j, a), pb = Raw(road, j, end);
				x += ((double(pa.x) - point.x) + (double(pb.x) - point.x)) * .5 * (double(end) - a);
				y += ((double(pa.y) - point.y) + (double(pb.y) - point.y)) * .5 * (double(end) - a);
				a = end;
			}
			if (j + 2 < n) ++j;
		}
		Point fa = Raw(road, Segment(road, first), first), fb = Raw(road, Segment(road, last), last);
		float dx = fb.x - fa.x, dy = fb.y - fa.y;
		s.along = along;
		s.centre = point;
		if (a >= last) {
			s.centre.x = float(point.x + x / (2 * kSmoothWindow));
			s.centre.y = float(point.y + y / (2 * kSmoothWindow));
		}
		//the averaged line runs parallel to the chord its average is taken over
		if (std::hypot(dx, dy) > 1) s.heading = std::atan2(dx, dy);
		else {
			const Point& p = road.nodes[i].point;
			const Point& q = road.nodes[i + 1].point;
			s.heading = std::atan2(q.x - p.x, q.y - p.y);
		}
		Reach(road, along, s.left, s.right);
		Paved(road, along, s.pavedLeft, s.pavedRight);
		s.speedLimit = (std::min)(road.nodes[i].speedLimit, road.nodes[i + 1].speedLimit);
		s.passing = road.nodes[i].passing && road.nodes[i + 1].passing;
		return s;
	}

	float Bend(const Road& road, float along)
	{
		if (!Usable(road) || road.bend.size() != road.nodes.size()) return 0;
		along = (std::max)(0.0f, (std::min)(along, road.length));
		const uint32_t i = Segment(road, along);
		const float t = (std::max)(0.0f, (std::min)(1.0f, Fraction(road, i, along)));
		return road.bend[i] + (road.bend[i + 1] - road.bend[i]) * t;
	}

	Point Place(const Road& road, float along, float across)
	{
		Station s = At(road, along);
		return {s.centre.x + std::cos(s.heading) * across, s.centre.y - std::sin(s.heading) * across, s.centre.z};
	}

	float Own(const Road& road, uint8_t direction, float along) { return direction ? road.length - along : along; }

	float Forward(const Road& road, uint8_t direction, float own) { return direction ? road.length - own : own; }

	float Lane(const Road& road, float along, uint8_t direction, float halfWidth)
	{
		if (!Usable(road)) return 0;
		float left, right;
		Reach(road, along, left, right);
		float divider = Divider(road, left, right);
		left += divider;
		right -= divider;
		float own = direction ? left : right, other = direction ? right : left;
		float o;
		if (own + other < 2 * (halfWidth + kEdge)) o = (own - other) * .5f;
		else o = (std::max)((std::min)(own - halfWidth - kEdge, (std::max)(kLaneOffset, halfWidth + kCentreGap)), -(other - halfWidth - kEdge));
		return divider + (direction ? -o : o);
	}

	bool Locate(const Road& road, Point at, float hint, float window, Station& out)
	{
		if (!road.ready || !Usable(road) || !(window >= 0)) return false;
		float lo = (std::max)(0.0f, hint - window), hi = (std::min)(road.length, hint + window);
		if (lo > hi) return false;
		float best = kFar, bestAlong = 0;
		for (uint32_t i = Segment(road, lo), last = Segment(road, hi); i <= last; ++i) {
			const Node& na = road.nodes[i];
			const Node& nb = road.nodes[i + 1];
			float t;
			SegmentDistance({at.x, at.y}, {na.point.x, na.point.y}, {nb.point.x, nb.point.y}, t);
			float along = road.along[i] + t * (road.along[i + 1] - road.along[i]);
			along = (std::max)(lo, (std::min)(hi, along));
			t = Fraction(road, i, along);
			Point c = Raw(road, i, along);
			float gap = std::hypot(at.x - c.x, at.y - c.y);
			float tolerance = na.heightTolerance + (nb.heightTolerance - na.heightTolerance) * t + kHeightSlack;
			if (std::fabs(at.z - c.z) > tolerance) continue;
			float reach = (std::max)(na.left + (nb.left - na.left) * t, na.right + (nb.right - na.right) * t) + kLocateReach;
			if (gap > reach) continue;
			float score = gap + kHintCost * (std::max)(0.0f, std::fabs(along - hint) - kHintSlack);
			if (score >= best) continue;
			best = score;
			bestAlong = along;
		}
		if (best == kFar) return false;
		//the foot of the perpendicular on the averaged line, followed from the hint as well as from the raw nearest, so where
		//the line bulges and two feet exist the one the ride was at is kept while it lasts
		auto settle = [&](float along, Station& s) {
			for (uint32_t k = 0; k < kSettle; ++k) {
				s = At(road, along);
				float step = (at.x - s.centre.x) * std::sin(s.heading) + (at.y - s.centre.y) * std::cos(s.heading);
				step = (std::max)(-kSettleStep, (std::min)(kSettleStep, step));
				along = (std::max)(lo, (std::min)(hi, along + step));
				if (std::fabs(step) < 1) break;
			}
			s = At(road, along);
			return std::hypot(at.x - s.centre.x, at.y - s.centre.y) + kHintCost * (std::max)(0.0f, std::fabs(along - hint) - kHintSlack);
		};
		Station fromRaw, fromHint;
		float raw = settle(bestAlong, fromRaw), kept = settle((std::max)(lo, (std::min)(hi, hint)), fromHint);
		out = kept <= raw ? fromHint : fromRaw;
		out.across = (at.x - out.centre.x) * std::cos(out.heading) - (at.y - out.centre.y) * std::sin(out.heading);
		return true;
	}

	float Clearance(const Road& road, Point at, float hint, float window)
	{
		if (!road.ready || !Usable(road) || !(window >= 0)) return -kFar;
		float lo = (std::max)(0.0f, hint - window), hi = (std::min)(road.length, hint + window);
		if (lo > hi) return -kFar;
		float best = kFar, clearance = -kFar;
		for (uint32_t i = Segment(road, lo), last = Segment(road, hi); i <= last; ++i) {
			const Node& na = road.nodes[i];
			const Node& nb = road.nodes[i + 1];
			float t;
			SegmentDistance({at.x, at.y}, {na.point.x, na.point.y}, {nb.point.x, nb.point.y}, t);
			float along = (std::max)(lo, (std::min)(hi, road.along[i] + t * (road.along[i + 1] - road.along[i])));
			t = Fraction(road, i, along);
			Point c = Raw(road, i, along);
			float dx = at.x - c.x, dy = at.y - c.y;
			float gap = std::hypot(dx, dy);
			float score = gap + kHintCost * (std::max)(0.0f, std::fabs(along - hint) - kHintSlack);
			if (score >= best) continue;
			best = score;
			Vec tangent = Tangent(road, i);
			float across = dx * tangent.y - dy * tangent.x;
			float left = na.left + (nb.left - na.left) * t, right = na.right + (nb.right - na.right) * t;
			clearance = (std::min)(right - across, left + across);
		}
		return clearance;
	}

	bool Find(const Road& road, Point at, float heading, float reach, Station& out, uint8_t& direction)
	{
		if (!road.ready || !Usable(road)) return false;
		float best = kFar, bestAlong = 0;
		uint8_t bestDirection = 0;
		for (uint32_t i = 0; i + 1 < road.nodes.size(); ++i) {
			const Node& na = road.nodes[i];
			const Node& nb = road.nodes[i + 1];
			float segment = std::atan2(nb.point.x - na.point.x, nb.point.y - na.point.y);
			float ahead = std::fabs(Wrap(heading - segment)), back = std::fabs(Wrap(heading - segment - kPi));
			if (ahead > kFindAngle && back > kFindAngle) continue;
			float t;
			float gap = SegmentDistance({at.x, at.y}, {na.point.x, na.point.y}, {nb.point.x, nb.point.y}, t);
			if (gap > reach || gap >= best) continue;
			float z = na.point.z + (nb.point.z - na.point.z) * t;
			if (std::fabs(at.z - z) > na.heightTolerance + (nb.heightTolerance - na.heightTolerance) * t + kHeightSlack) continue;
			best = gap;
			bestAlong = road.along[i] + t * (road.along[i + 1] - road.along[i]);
			bestDirection = ahead <= back ? 0 : 1;
		}
		if (best == kFar) return false;
		out = At(road, bestAlong);
		out.across = (at.x - out.centre.x) * std::cos(out.heading) - (at.y - out.centre.y) * std::sin(out.heading);
		direction = bestDirection;
		return true;
	}

	void Project(const Road& road, const Footprint* prints, uint32_t count, std::vector<Blocker>& out)
	{
		out.clear();
		if (!road.ready || !Usable(road) || !prints) return;
		const uint32_t n = uint32_t(road.nodes.size());
		for (uint32_t k = 0; k < count; ++k) {
			const Footprint& f = prints[k];
			float c = std::cos(f.yaw), s = std::sin(f.yaw);
			//the outline in the world: the plan shape when known, else the box's four corners
			static thread_local std::vector<Vec> corners;
			corners.clear();
			if (f.outline && f.outlineCount >= 3)
				for (uint32_t j = 0; j < f.outlineCount; ++j) corners.push_back({f.x + f.outline[j].x * c + f.outline[j].y * s, f.y - f.outline[j].x * s + f.outline[j].y * c});
			else {
				const float lx[4] = {f.minX, f.maxX, f.maxX, f.minX}, ly[4] = {f.minY, f.minY, f.maxY, f.maxY};
				for (int j = 0; j < 4; ++j) corners.push_back({f.x + lx[j] * c + ly[j] * s, f.y - lx[j] * s + ly[j] * c});
			}
			Vec middle{0, 0};
			for (const Vec& corner : corners) {
				middle.x += corner.x / corners.size();
				middle.y += corner.y / corners.size();
			}
			float radius = 0;
			for (const Vec& corner : corners) radius = (std::max)(radius, std::hypot(corner.x - middle.x, corner.y - middle.y));
			//the leg of the road the box stands by, judged from its middle
			float nearest = kFar, centreAlong = 0, roadZ = 0, reach = 0;
			for (uint32_t i = 0; i + 1 < n; ++i) {
				const Node& na = road.nodes[i];
				const Node& nb = road.nodes[i + 1];
				float t;
				float gap = SegmentDistance(middle, {na.point.x, na.point.y}, {nb.point.x, nb.point.y}, t);
				if (gap >= nearest) continue;
				nearest = gap;
				centreAlong = road.along[i] + t * (road.along[i + 1] - road.along[i]);
				roadZ = na.point.z + (nb.point.z - na.point.z) * t;
				reach = (std::max)((std::max)(na.left, na.right), (std::max)(nb.left, nb.right));
			}
			//a static on the verge counts too, a body may use the verge to pass or to wait
			if (nearest > reach + kVerge + radius + kMargin) continue;
			if (f.keepOut ? roadZ < f.z + f.minZ || roadZ > f.z + f.maxZ : f.z + f.maxZ < roadZ + kStep || f.z + f.minZ > roadZ + kHeadroom) continue;
			//each point of the box measured from its nearest place on that leg, along there and across as signed distance, so
			//a small box by a bend or a kink stays as small as it is
			float lo = (std::max)(0.0f, centreAlong - radius - kProjectWindow), hi = (std::min)(road.length, centreAlong + radius + kProjectWindow);
			uint32_t first = Segment(road, lo), last = Segment(road, hi);
			//the box's outline measured in runs of along, so a long or slanted box becomes a flight of pieces each as wide as the
			//box is there, not one block the size of everything it spans
			struct Run {
				float begin = kFar, end = -kFar, low = kFar, high = -kFar;
				bool used = false;
			};
			const float runFrom = (std::max)(0.0f, lo);
			std::vector<Run> runs(uint32_t((hi - runFrom) / kProjectRun) + 2);
			uint32_t samples = 0, past = 0, within = 0;
			auto measure = [&](Vec p) {
				float best = kFar, along = 0, across = 0, band = 0;
				bool outside = false;
				for (uint32_t i = first; i <= last; ++i) {
					const Point& a = road.nodes[i].point;
					const Point& b = road.nodes[i + 1].point;
					float t;
					float gap = SegmentDistance(p, {a.x, a.y}, {b.x, b.y}, t);
					if (gap >= best) continue;
					Vec tangent = Tangent(road, i);
					float side = (p.x - a.x) * tangent.y - (p.y - a.y) * tangent.x;
					best = gap;
					along = road.along[i] + t * (road.along[i + 1] - road.along[i]);
					//past either end of the road across is the offset from its line carried on, not the distance to its end
					bool beyond = (i == 0 && t <= 0) || (i + 2 == n && t >= 1);
					across = beyond ? side : side < 0 ? -gap
													  : gap;
					outside = beyond;
					band = (std::max)((std::max)(road.nodes[i].left, road.nodes[i].right), (std::max)(road.nodes[i + 1].left, road.nodes[i + 1].right));
				}
				++samples;
				past += outside;
				//a point of the outline beyond the road and its verge is nobody's concern, and far off a winding road its
				//nearest leg may be another leg altogether
				if (best > band + kVerge + kMargin) return;
				++within;
				uint32_t bin = (std::min)(uint32_t(runs.size() - 1), uint32_t((std::max)(0.0f, along - runFrom) / kProjectRun));
				Run& r = runs[bin];
				r.used = true;
				r.begin = (std::min)(r.begin, along);
				r.end = (std::max)(r.end, along);
				r.low = (std::min)(r.low, across);
				r.high = (std::max)(r.high, across);
			};
			measure(middle);
			for (size_t j = 0; j < corners.size(); ++j) {
				Vec a = corners[j], b = corners[(j + 1) % corners.size()];
				uint32_t steps = (std::min)(kMaxEdgeSamples, (std::max)(1u, uint32_t(std::ceil(std::hypot(b.x - a.x, b.y - a.y) / kEdgeSample))));
				for (uint32_t q = 0; q < steps; ++q) measure({a.x + (b.x - a.x) * q / steps, a.y + (b.y - a.y) * q / steps});
			}
			//wholly past an end of the road, or never near it, it stands in nobody's way
			if (past == samples || !within) continue;
			//runs side by side whose across nearly agree are one piece, a straight body is one blocker
			std::vector<Blocker> pieces;
			int lastBin = -2;
			for (uint32_t bin = 0; bin < runs.size(); ++bin) {
				const Run& r = runs[bin];
				if (!r.used) continue;
				if (!pieces.empty() && int(bin) == lastBin + 1 && std::fabs(r.low - pieces.back().low) < kProjectMergeAcross && std::fabs(r.high - pieces.back().high) < kProjectMergeAcross) {
					Blocker& b = pieces.back();
					b.begin = (std::min)(b.begin, r.begin);
					b.end = (std::max)(b.end, r.end);
					b.low = (std::min)(b.low, r.low);
					b.high = (std::max)(b.high, r.high);
				} else {
					Blocker b;
					b.begin = r.begin;
					b.end = r.end;
					b.low = r.low;
					b.high = r.high;
					pieces.push_back(b);
				}
				lastBin = int(bin);
			}
			for (Blocker& blocker : pieces) {
				//across is measured from the averaged centre line the lanes are placed on
				float mid = (blocker.begin + blocker.end) * .5f;
				uint32_t i = Segment(road, mid);
				Station smooth = At(road, mid);
				Point raw = Raw(road, i, mid);
				float shift = (raw.x - smooth.centre.x) * std::cos(smooth.heading) - (raw.y - smooth.centre.y) * std::sin(smooth.heading);
				blocker.low += shift - kMargin;
				blocker.high += shift + kMargin;
				blocker.begin -= kMargin;
				blocker.end += kMargin;
				float left, right, narrowLeft, narrowRight;
				Reach(road, mid, left, right);
				MinReach(road, blocker.begin, blocker.end, narrowLeft, narrowRight);
				left = (std::max)(left, narrowLeft);
				right = (std::max)(right, narrowRight);
				//kept while its box comes within kMargin + kVerge of an edge: a body hugging the edge, its turned corners and a
				//frustrated ride on the verge all reach past it
				if (blocker.high <= -left - kVerge || blocker.low >= right + kVerge) continue;
				//a box taller than the headroom over the whole width is a span the road was baked under, its feet off the road
				if (!f.keepOut && blocker.low <= -narrowLeft && blocker.high >= narrowRight && f.maxZ - f.minZ > kHeadroom) continue;
				blocker.ref = f.ref;
				blocker.kind = BlockerKind::Static;
				out.push_back(blocker);
			}
		}
		//every piece stands on its own, the free bands take them one by one: joined boxes grew into walls across whole roads
		std::sort(out.begin(), out.end(), [](const Blocker& a, const Blocker& b) { return a.begin < b.begin; });
	}

	void KeepOut(Point centre, float radius, float height, uint32_t ref, Point* outline, Footprint& out)
	{
		//the polygon's corners stand out past the disc so its edges touch it
		const float corner = radius / std::cos(kPi / kKeepOutSides);
		for (uint32_t i = 0; i < kKeepOutSides; ++i) {
			const float angle = 2 * kPi * i / kKeepOutSides;
			outline[i] = {corner * std::cos(angle), corner * std::sin(angle), 0};
		}
		out = {};
		out.x = centre.x;
		out.y = centre.y;
		out.z = centre.z;
		out.minX = out.minY = -corner;
		out.maxX = out.maxY = corner;
		out.minZ = -height;
		out.maxZ = height;
		out.ref = ref;
		out.outline = outline;
		out.outlineCount = kKeepOutSides;
		out.keepOut = true;
	}

	Clearances Relief(float frustration)
	{
		float f = (std::max)(0.0f, (std::min)(1.0f, frustration)), keep = 1 - (1 - kClearanceFloor) * f;
		Clearances c;
		c.passGap = kPassGap * keep;
		c.shrink = kMargin * (1 - keep);
		c.edge = kEdge - (kEdge + kVerge) * f;
		return c;
	}

	void Share(const Road& road, const std::vector<Blocker>& blockers, const float halfWidth[2], float frustration, SharedSpace& out)
	{
		out.two.clear();
		out.side0.clear();
		out.side1.clear();
		out.single.clear();
		out.need.clear();
		out.step = kPathStep;
		if (!road.ready || !Usable(road)) return;
		const Clearances c = Relief(frustration);
		//the divider eases at half the slope a path takes, so a body following it over its length still keeps up
		const float step = kPathStep, turn = kSlope * .5f * kPathStep, w0 = halfWidth[0], w1 = halfWidth[1];
		const uint32_t count = uint32_t(road.length / step) + 1;
		out.two.assign(count, 0);
		out.side0.assign(count, -kFar);
		out.side1.assign(count, kFar);
		thread_local std::vector<const Blocker*> sorted;
		sorted.clear();
		for (const Blocker& b : blockers) sorted.push_back(&b);
		std::sort(sorted.begin(), sorted.end(), [](const Blocker* a, const Blocker* b) { return a->begin < b->begin; });
		float longest = 0;
		for (const Blocker* b : sorted) longest = (std::max)(longest, b->end - b->begin);
		thread_local std::vector<float> want, lowest, highest;
		thread_local std::vector<uint8_t> needs;
		needs.assign(count, 0);
		want.assign(count, 0);
		lowest.assign(count, 0);
		highest.assign(count, 0);
		size_t first = 0;
		for (uint32_t k = 0; k < count; ++k) {
			//a body centred here reaches half a long ride either way, so what it would be beside counts here
			const float along = (std::min)(road.length, k * step), a = along - step * .5f - kShareReach, b = along + step * .5f + kShareReach;
			float left, right;
			Reach(road, along, left, right);
			float cuts[2][kMaxGaps];
			uint32_t cut = 0;
			while (first < sorted.size() && sorted[first]->begin < a - longest) ++first;
			for (size_t i = first; i < sorted.size() && sorted[i]->begin <= b && cut < kMaxGaps; ++i) {
				const Blocker& x = *sorted[i];
				if (x.end < a) continue;
				cuts[0][cut] = x.low + c.shrink - c.passGap;
				cuts[1][cut++] = x.high - c.shrink + c.passGap;
			}
			for (uint32_t i = 0; i < cut; ++i)
				for (uint32_t j = i + 1; j < cut; ++j)
					if (cuts[0][j] < cuts[0][i]) {
						std::swap(cuts[0][i], cuts[0][j]);
						std::swap(cuts[1][i], cuts[1][j]);
					}
			//the free gaps across, each edge's clearance inside it
			float glo[kMaxGaps + 1], ghi[kMaxGaps + 1];
			uint32_t gaps = 0;
			float cursor = -left + c.edge, high = right - c.edge;
			for (uint32_t i = 0; i <= cut; ++i) {
				float end = i < cut ? (std::min)(cuts[0][i], high) : high;
				if (end > cursor) {
					glo[gaps] = cursor;
					ghi[gaps++] = end;
				}
				if (i < cut) cursor = (std::max)(cursor, cuts[1][i]);
			}
			//each way takes the gap round its lane that holds its body, else the nearest that does
			int32_t pick[2] = {-1, -1};
			for (uint8_t d = 0; d < 2; ++d) {
				const float w = d ? w1 : w0, lane = Lane(road, along, d, w);
				bool kept = false;
				for (uint32_t g = 0; g < gaps; ++g) kept = kept || (lane - w >= glo[g] && lane + w <= ghi[g]);
				if (!kept) needs[k] |= uint8_t(1 << d);
				float best = kFar;
				for (uint32_t g = 0; g < gaps; ++g) {
					if (ghi[g] - glo[g] < 2 * w) continue;
					float miss = lane < glo[g] + w ? glo[g] + w - lane : lane > ghi[g] - w ? lane - (ghi[g] - w)
																						   : 0.0f;
					if (miss < best) {
						best = miss;
						pick[d] = int32_t(g);
					}
				}
			}
			//where neither way finds a gap the road is closed, which no section opens
			if (pick[0] < 0 && pick[1] < 0) needs[k] = 4;
			//single file, each way may use all of the gap it takes
			out.side0[k] = pick[0] >= 0 ? glo[pick[0]] : -left + c.edge;
			out.side1[k] = pick[1] >= 0 ? ghi[pick[1]] : right - c.edge;
			if (pick[0] < 0 || pick[1] < 0) continue;
			if (pick[0] != pick[1]) {
				//apart, each in its own gap, the back way's on the left
				if (glo[pick[0]] < glo[pick[1]]) continue;
				out.two[k] = 2;
				out.side0[k] = glo[pick[0]];
				out.side1[k] = ghi[pick[1]];
				continue;
			}
			const float lo = glo[pick[0]], hi = ghi[pick[0]];
			lowest[k] = lo + 2 * w1 + c.passGap * .5f;
			highest[k] = hi - 2 * w0 - c.passGap * .5f;
			if (lowest[k] > highest[k]) continue;
			out.two[k] = 1;
			//the painted centre where each way's lane, as near as the gap lets it, fits its side of it, else what is left shared as
			//the ways' widths are, so neither is pinned against the divider
			const float lane0 = (std::min)(Lane(road, along, 0, w0), hi - w0), lane1 = (std::max)(Lane(road, along, 1, w1), lo + w1);
			const float l = lane1 + w1 + c.passGap * .5f, r = lane0 - w0 - c.passGap * .5f;
			const float share = w0 + w1 > 0 ? w1 / (w0 + w1) : .5f;
			want[k] = l <= 0 && r >= 0 ? 0.0f : lowest[k] + (highest[k] - lowest[k]) * share;
			//and never so near either bound that the way there is pinned against it with nothing to spare
			const float spare = (highest[k] - lowest[k]) * kDividerSpare;
			if (w1 > 0) lowest[k] += spare;
			if (w0 > 0) highest[k] -= spare;
			want[k] = (std::max)(lowest[k], (std::min)(highest[k], want[k]));
			want[k] = (std::max)(lowest[k], (std::min)(highest[k], want[k]));
		}
		//eased along over each run where both share one gap: of the places inside the room for both that an eased divider can
		//reach and still go on from, the one nearest where it would rather be, the way a path is picked
		thread_local std::vector<float> reachLo, reachHi;
		reachLo.assign(count, 0.0f);
		reachHi.assign(count, 0.0f);
		for (uint32_t k = 0; k < count; ++k) {
			if (out.two[k] != 1) continue;
			bool joined = k && out.two[k - 1] == 1;
			reachLo[k] = joined ? (std::max)(lowest[k], reachLo[k - 1] - turn) : lowest[k];
			reachHi[k] = joined ? (std::min)(highest[k], reachHi[k - 1] + turn) : highest[k];
			if (reachLo[k] > reachHi[k]) reachLo[k] = reachHi[k] = (lowest[k] + highest[k]) * .5f;
		}
		for (uint32_t k = count - 1; k-- > 0;)
			if (out.two[k] == 1 && out.two[k + 1] == 1) {
				float lo = (std::max)(reachLo[k], reachLo[k + 1] - turn), hi = (std::min)(reachHi[k], reachHi[k + 1] + turn);
				if (lo <= hi) reachLo[k] = lo, reachHi[k] = hi;
			}
		for (uint32_t k = 0; k < count; ++k) {
			if (out.two[k] != 1) continue;
			float lo = reachLo[k], hi = reachHi[k];
			if (k && out.two[k - 1] == 1) lo = (std::max)(lo, want[k - 1] - turn), hi = (std::min)(hi, want[k - 1] + turn);
			want[k] = lo <= hi ? (std::max)(lo, (std::min)(hi, want[k])) : (std::max)(reachLo[k], (std::min)(reachHi[k], want[k]));
		}
		for (uint32_t k = 0; k < count; ++k) {
			if (out.two[k] == 1) {
				out.side0[k] = want[k] + c.passGap * .5f;
				out.side1[k] = want[k] - c.passGap * .5f;
			}
			if (out.two[k] || needs[k] == 4) continue;
			float a = (std::max)(0.0f, k * step - step * .5f), b = (std::min)(road.length, k * step + step * .5f);
			if (!out.single.empty() && a <= out.single.back().end + 1) {
				out.single.back().end = b;
				out.need.back() |= needs[k];
			} else {
				out.single.push_back({a, b});
				out.need.push_back(needs[k]);
			}
		}
		//the sides open toward a single file stretch at the divider's ease, so both ways can move over to take it
		for (uint32_t k = 1; k < count; ++k) {
			out.side0[k] = (std::min)(out.side0[k], out.side0[k - 1] + turn);
			out.side1[k] = (std::max)(out.side1[k], out.side1[k - 1] - turn);
		}
		for (uint32_t k = count - 1; k-- > 0;) {
			out.side0[k] = (std::min)(out.side0[k], out.side0[k + 1] + turn);
			out.side1[k] = (std::max)(out.side1[k], out.side1[k + 1] - turn);
		}
	}

	void Plot(const Road& road, const std::vector<Blocker>& blockers, uint8_t direction, float halfWidth, float front, float rear, float fromOwn,
		float toOwn, float at, Path& out)
	{
		Plot(road, blockers, direction, halfWidth, front, rear, fromOwn, toOwn, at, out, nullptr, 0);
	}

	void Plot(const Road& road, const std::vector<Blocker>& blockers, uint8_t direction, float halfWidth, float front, float rear, float fromOwn,
		float toOwn, float at, Path& out, const SharedSpace* divider, float frustration)
	{
		Plot(road, blockers, direction, halfWidth, front, rear, fromOwn, toOwn, at, out, divider, frustration, kFar);
	}

	void Plot(const Road& road, const std::vector<Blocker>& blockers, uint8_t direction, float halfWidth, float front, float rear, float fromOwn,
		float toOwn, float at, Path& out, const SharedSpace* divider, float frustration, float now, const Guide* guide)
	{
		const Clearances clear = Relief(frustration);
		out = Path{};
		out.direction = direction;
		out.step = kPathStep;
		//places on a fixed grid of own along, so the stretches read off a path do not shift as the ride moves
		fromOwn = std::floor(fromOwn / kPathStep) * kPathStep;
		out.from = fromOwn;
		if (!road.ready || !Usable(road) || !(toOwn > fromOwn)) return;
		const float w = halfWidth, step = kPathStep, turn = kSlope * kPathStep;
		//the place the ride stands at, where a way from its body starts
		const uint32_t start = at > fromOwn ? uint32_t((at - fromOwn) / step + .5f) : 0;
		const uint32_t count = (std::min)(kMaxPathSamples, uint32_t((toOwn - fromOwn) / step) + 1);
		const float lo = fromOwn - rear - step, hi = fromOwn + (count - 1) * step + front + step;
		struct Near {
			float begin, end, low, high;
			uint32_t ref;
			bool beside;
		};
		thread_local std::vector<Near> nearby;
		thread_local std::vector<Gaps> free, reach, back;
		nearby.clear();
		for (const Blocker& b : blockers) {
			float begin = Own(road, direction, direction ? b.end : b.begin), end = Own(road, direction, direction ? b.begin : b.end);
			if (end < lo || begin > hi) continue;
			nearby.push_back({begin, end, b.low, b.high, b.ref, begin < at + front && end > at - rear});
		}
		std::sort(nearby.begin(), nearby.end(), [](const Near& a, const Near& b) { return a.begin < b.begin; });
		free.resize(count);
		std::vector<uint32_t>& refs = PathRefs();
		refs.assign(count, 0);
		//each place's lane and reach once, the reach over a body's length the least of the places it spans
		thread_local std::vector<float> lanes, lefts, rights, alongs, shifts;
		lanes.resize(count);
		lefts.resize(count);
		rights.resize(count);
		alongs.resize(count);
		shifts.assign(count, 0.0f);
		for (uint32_t k = 0; k < count; ++k) {
			float along = (std::max)(0.0f, (std::min)(road.length, Forward(road, direction, fromOwn + k * step)));
			alongs[k] = along;
			Reach(road, along, lefts[k], rights[k]);
			lanes[k] = Lane(road, along, direction, w);
			if (guide && guide->count) {
				const float t = (std::max)(0.0f, (std::min)(float(guide->count - 1), (fromOwn + k * step - guide->from) / (std::max)(1.0f, guide->step)));
				const uint32_t i = (std::min)(uint32_t(t), guide->count - 1), j = (std::min)(i + 1, guide->count - 1);
				const float f = t - float(i);
				if (guide->offset) shifts[k] = guide->offset[i] + (guide->offset[j] - guide->offset[i]) * f;
				if (guide->prefer) lanes[k] = guide->prefer[i] + (guide->prefer[j] - guide->prefer[i]) * f;
			}
		}
		const int32_t behindSamples = int32_t(std::ceil((rear + step * .5f) / step)), aheadSamples = int32_t(std::ceil((front + step * .5f) / step));
		//the body is straight along its path's heading where its centre is, so where the path bends its ends stand off the path by
		//as much as the path leaves that heading over their length, and on a road bend by their length squared over twice the
		//radius. a first path gives those, and the path is plotted again with the body that much wider where they show
		thread_local std::vector<float> plain, shape, slopes, bendLow, bendHigh;
		plain.clear();
		shape.clear();
		float plainClosed = kFar;
		uint32_t plainRef = 0;
		const float span = (std::max)(front, rear), most = span * span / (2 * kTightestTurn);
		//how far the straight body centred at place k stands off the first path, right and left, over the places j0 to j1
		auto stand = [&](int32_t k, int32_t j0, int32_t j1, float& low, float& high) {
			low = high = 0;
			const int32_t n = int32_t(shape.size());
			if (k >= n) return;
			for (int32_t j = (std::max)(0, j0); j <= (std::min)(n - 1, j1); ++j) {
				float body = shape[k] + slopes[k] * float(j - k) * step;
				high = (std::max)(high, body - (std::max)(shape[k], shape[j]));
				low = (std::max)(low, (std::min)(shape[k], shape[j]) - body);
			}
			low = (std::min)(low, most) + bendLow[k];
			high = (std::min)(high, most) + bendHigh[k];
		};
		for (int round = 0; round < 2; ++round) {
			out.lateral.clear();
			out.closed = kFar;
			out.closedRef = 0;
			//every centre place's free stretches across: the road less every blocker the body would be beside there
			for (uint32_t k = 0; k < count; ++k) {
				//half a step more either side, so the body between two places is covered too
				const float sk = fromOwn + k * step, first = sk - rear - step * .5f, last = sk + front + step * .5f;
				float left = kFar, right = kFar;
				for (int32_t j = (std::max)(0, int32_t(k) - behindSamples); j <= (std::min)(int32_t(count) - 1, int32_t(k) + aheadSamples); ++j) {
					left = (std::min)(left, lefts[j]);
					right = (std::min)(right, rights[j]);
				}
				//the body's half width either side here, grown against blockers by how far its straight ends stand off the path. the
				//road's edge and the divider are no wall, they take the plain width
				const float w = halfWidth;
				float roadLow = -left + w + clear.edge, roadHigh = right - w - clear.edge;
				if (roadLow > roadHigh) roadLow = roadHigh = (right - left) * .5f;
				//its side of the divider, which already counts what a body centred here is beside
				if (divider) {
					uint32_t i = uint32_t(alongs[k] / divider->step + .5f);
					if (i < divider->two.size()) {
						if (direction) roadHigh = (std::min)(roadHigh, divider->side1[i] - w);
						else roadLow = (std::max)(roadLow, divider->side0[i] + w);
					}
				}
				if (roadLow > roadHigh) roadLow = roadHigh = direction ? roadHigh : roadLow;
				for (int pass = 0; pass < 2; ++pass) {
					float cuts[2][kMaxGaps];
					uint32_t cut = 0;
					for (const Near& n : nearby) {
						if (n.begin > last) break;
						if (n.end < first || (pass && n.beside) || cut == kMaxGaps) continue;
						float low = 0, high = 0;
						stand(int32_t(k), int32_t(std::ceil(((std::max)(first, n.begin) - fromOwn) / step)), int32_t(std::floor(((std::min)(last, n.end) - fromOwn) / step)), low, high);
						cuts[0][cut] = n.low + clear.shrink - w - high - clear.passGap;
						cuts[1][cut++] = n.high - clear.shrink + w + low + clear.passGap;
						if (!refs[k]) refs[k] = n.ref;
					}
					Gaps& g = free[k];
					g.count = 0;
					float cursor = roadLow;
					//cuts taken in order of their low edge
					for (uint32_t i = 0; i < cut; ++i)
						for (uint32_t j = i + 1; j < cut; ++j)
							if (cuts[0][j] < cuts[0][i]) {
								std::swap(cuts[0][i], cuts[0][j]);
								std::swap(cuts[1][i], cuts[1][j]);
							}
					for (uint32_t i = 0; i <= cut && g.count < kMaxGaps; ++i) {
						float end = i < cut ? (std::min)(cuts[0][i], roadHigh) : roadHigh;
						if (end >= cursor) {
							g.lo[g.count] = cursor;
							g.hi[g.count++] = end;
						}
						if (i < cut) cursor = (std::max)(cursor, cuts[1][i]);
					}
					if (g.count) break;
				}
				//behind the ride nothing holds it, the way there only shapes how it eases back
				if (!free[k].count && sk < at) {
					free[k].count = 1;
					free[k].lo[0] = roadLow;
					free[k].hi[0] = roadHigh;
				}
				for (uint32_t i = 0; i < free[k].count; ++i) {
					free[k].lo[i] -= shifts[k];
					free[k].hi[i] -= shifts[k];
				}
			}
			//reachable places forward, then those that still have a way on, so the chosen way never runs into a dead end
			reach.resize(count);
			back.resize(count);
			//from where the ride stands its way can only start at its body, unless that is already inside a blocker's band
			auto forward = [&](float slack) {
				for (uint32_t k = 0; k < count; ++k) {
					if (k == 0) reach[0] = free[0];
					else {
						Gaps wider;
						Dilate(reach[k - 1], turn, wider);
						Meet(wider, free[k], reach[k]);
					}
					if (slack < kFar * .5f && k == start) {
						Gaps body, from;
						body.count = 1;
						body.lo[0] = now - slack;
						body.hi[0] = now + slack;
						Meet(reach[k], body, from);
						if (from.count) reach[k] = from;
					}
					if (!reach[k].count) return k;
				}
				return count;
			};
			//a body too near what it must go round turns harder than the ease at a crawl: the start widens a few eases at a time
			uint32_t reached = forward(now < kFar * .5f ? turn : kFar);
			for (float slack = 2 * turn; reached < count && now < kFar * .5f && slack <= 8 * turn; slack *= 2) reached = forward(slack);
			//the wider body must not close a way the plain one found, the plain way stands then
			if (round && reached < plain.size()) {
				out.lateral = plain;
				out.closed = plainClosed;
				out.closedRef = plainRef;
				break;
			}
			if (reached < count) {
				out.closed = fromOwn + reached * step;
				out.closedRef = refs[reached];
			}
			if (!reached) return;
			back[reached - 1] = reach[reached - 1];
			for (uint32_t k = reached - 1; k-- > 0;) {
				Gaps wider;
				Dilate(back[k + 1], turn, wider);
				Meet(reach[k], wider, back[k]);
			}
			out.lateral.reserve(reached);
			float previous = 0;
			for (uint32_t k = 0; k < reached; ++k) {
				float want = lanes[k];
				float l = k ? Nearest(back[k], want, previous - turn, previous + turn) : Nearest(back[k], want, -kFar, kFar);
				out.lateral.push_back(l);
				previous = l;
			}
			if (round) break;
			const int32_t n = int32_t(out.lateral.size());
			plain = out.lateral;
			plainClosed = out.closed;
			plainRef = out.closedRef;
			shape.resize(n);
			for (int32_t k = 0; k < n; ++k) shape[k] = plain[k] + shifts[k];
			slopes.assign(n, 0.0f);
			bendLow.assign(n, 0.0f);
			bendHigh.assign(n, 0.0f);
			bool grown = false;
			for (int32_t k = 0; k < n; ++k) {
				int32_t a = (std::max)(0, k - 1), b = (std::min)(n - 1, k + 1);
				slopes[k] = b > a ? (shape[b] - shape[a]) / (float(b - a) * step) : 0.0f;
				float a0 = Forward(road, direction, fromOwn + k * step - rear), a1 = Forward(road, direction, fromOwn + k * step + front);
				float turn = std::remainder(At(road, (std::max)(a0, a1)).heading - At(road, (std::min)(a0, a1)).heading, 2 * kPi);
				float bend = span * span * std::fabs(turn) / (std::max)(1.0f, front + rear) * .5f;
				//on a bend to the right the straight ends stand to the left of the curving road, and the other way round
				(turn > 0 ? bendLow[k] : bendHigh[k]) = bend;
				float low, high;
				stand(k, k - behindSamples, k + aheadSamples, low, high);
				grown = grown || low > 1 || high > 1;
			}
			if (!grown) break;
		}
		const uint32_t reached = uint32_t(out.lateral.size());
		//where the way takes the body over the centre line its lane keeps clear of, round a blocker or easing into and out of a
		//narrow stretch, its length added, are the stretches it borrows. where the lane itself crosses, the narrow span holds it
		auto crossing = [&](uint32_t k) {
			const float l = out.lateral[k] + shifts[k], lane = lanes[k] + shifts[k];
			return direction ? l + w > 0 && lane + w <= 0 : l - w < 0 && lane - w >= 0;
		};
		for (uint32_t k = 0; k < reached;) {
			if (!crossing(k)) {
				++k;
				continue;
			}
			uint32_t j = k;
			while (j + 1 < reached && crossing(j + 1)) ++j;
			float a = Forward(road, direction, fromOwn + k * step - rear), b = Forward(road, direction, fromOwn + j * step + front);
			Span span{(std::max)(0.0f, (std::min)(a, b)), (std::min)(road.length, (std::max)(a, b))};
			if (!out.borrowed.empty() && span.begin <= out.borrowed.back().end) out.borrowed.back().end = (std::max)(out.borrowed.back().end, span.end);
			else if (span.end > span.begin) out.borrowed.push_back(span);
			k = j + 1;
		}
	}

	float Lateral(const Road& road, uint8_t direction, float halfWidth, const Path& path, float own)
	{
		float t = (own - path.from) / path.step;
		if (path.lateral.empty() || t < 0 || t > float(path.lateral.size() - 1)) return Lane(road, Forward(road, direction, own), direction, halfWidth);
		uint32_t i = (std::min)(uint32_t(t), uint32_t(path.lateral.size() - 1));
		if (i + 1 >= path.lateral.size()) return path.lateral[i];
		float f = t - float(i);
		return path.lateral[i] + (path.lateral[i + 1] - path.lateral[i]) * f;
	}

	void Passages(const Road& road, const std::vector<Blocker>& blockers, uint8_t direction, float halfWidth, float fromOwn, float toOwn,
		std::vector<Passage>& out)
	{
		out.clear();
		if (!road.ready || !Usable(road)) return;
		if (fromOwn > toOwn) std::swap(fromOwn, toOwn);
		Path path;
		Plot(road, blockers, direction, halfWidth, kHalfLength, kHalfLength, fromOwn, toOwn, -kFar, path);
		const uint32_t count = uint32_t(path.lateral.size());
		//stretches off the lane, each with its furthest offset, borrowed where the body crosses the centre
		for (uint32_t k = 0; k < count;) {
			float own = path.from + k * path.step;
			float lane = Lane(road, Forward(road, direction, own), direction, halfWidth);
			if (std::fabs(path.lateral[k] - lane) < 1) {
				++k;
				continue;
			}
			uint32_t j = k;
			float furthest = path.lateral[k], most = std::fabs(path.lateral[k] - lane);
			bool borrowed = false;
			while (j < count) {
				float o = path.from + j * path.step;
				float l = Lane(road, Forward(road, direction, o), direction, halfWidth);
				if (std::fabs(path.lateral[j] - l) < 1) break;
				if (std::fabs(path.lateral[j] - l) > most) {
					most = std::fabs(path.lateral[j] - l);
					furthest = path.lateral[j];
				}
				borrowed = borrowed || (direction ? path.lateral[j] + halfWidth > 0 : path.lateral[j] - halfWidth < 0);
				++j;
			}
			float a = Forward(road, direction, own), b = Forward(road, direction, path.from + (j - 1) * path.step);
			Passage passage;
			passage.begin = (std::min)(a, b);
			passage.end = (std::max)(a, b);
			passage.across = furthest;
			passage.borrowed = borrowed;
			out.push_back(passage);
			k = j;
		}
		if (path.closed < kFar) {
			Passage passage;
			float a = Forward(road, direction, path.closed), b = Forward(road, direction, path.closed + kHalfLength);
			passage.begin = (std::min)(a, b);
			passage.end = (std::max)(a, b);
			passage.across = count ? path.lateral.back() : Lane(road, a, direction, halfWidth);
			passage.ref = path.closedRef;
			passage.closed = true;
			out.push_back(passage);
		}
	}

	float Lateral(const Road& road, uint8_t direction, float halfWidth, const std::vector<Passage>& passages, float own)
	{
		if (!Usable(road)) return 0;
		float along = Forward(road, direction, own);
		float o = Lane(road, along, direction, halfWidth);
		//the largest shift each way, summed, so shifts to opposite sides hand over without a step
		float right = 0, left = 0;
		for (const Passage& p : passages) {
			if (p.closed) continue;
			float mid = (p.begin + p.end) * .5f;
			float ease = std::fabs(p.across - Lane(road, mid, direction, halfWidth)) / kSlope;
			float coreBegin = (std::min)(mid, p.begin + ease), coreEnd = (std::max)(mid, p.end - ease);
			float distance = along < coreBegin ? coreBegin - along : along > coreEnd ? along - coreEnd
																					 : 0.0f;
			float limit = kSlope * distance;
			float shift = p.across + (std::max)(-limit, (std::min)(limit, o - p.across)) - o;
			right = (std::max)(right, shift);
			left = (std::min)(left, shift);
		}
		return o + right + left;
	}

	const char* Widen(const Road& road, const Roadside* beside, uint32_t count, Road& out)
	{
		out = Road{};
		out.trafficHalfWidth = road.trafficHalfWidth;
		if (!road.ready || !Usable(road)) return "road not ready";
		//the growth either side at a forward along, the readings joined linearly and run down to nothing a step past either end
		auto grown = [&](float along, float& left, float& right) {
			left = right = 0;
			for (uint32_t b = 0; b < count; ++b) {
				const Roadside& g = beside[b];
				const uint32_t n = (std::min)(uint32_t(g.left.size()), uint32_t(g.right.size()));
				if (!n || !(g.step > 0)) continue;
				const float k = (along - g.begin) / g.step;
				if (k <= -1 || k >= float(n)) continue;
				float l = 0, r = 0;
				if (k < 0) {
					l = g.left[0] * (1 + k);
					r = g.right[0] * (1 + k);
				} else if (k > float(n - 1)) {
					l = g.left[n - 1] * (float(n) - k);
					r = g.right[n - 1] * (float(n) - k);
				} else {
					const uint32_t i = (std::min)(uint32_t(k), n - 1), j = (std::min)(i + 1, n - 1);
					const float t = k - float(i);
					l = g.left[i] + (g.left[j] - g.left[i]) * t;
					r = g.right[i] + (g.right[j] - g.right[i]) * t;
				}
				left = (std::max)(left, l);
				right = (std::max)(right, r);
			}
		};
		thread_local std::vector<float> marks;
		marks.clear();
		for (uint32_t b = 0; b < count; ++b) {
			const Roadside& g = beside[b];
			const uint32_t n = (std::min)(uint32_t(g.left.size()), uint32_t(g.right.size()));
			if (!n || !(g.step > 0)) continue;
			for (int32_t i = -1; i <= int32_t(n); ++i) {
				const float along = g.begin + float(i) * g.step;
				if (along > 0 && along < road.length) marks.push_back(along);
			}
		}
		std::sort(marks.begin(), marks.end());
		const uint32_t n = uint32_t(road.nodes.size());
		out.nodes.reserve(n + marks.size());
		size_t m = 0;
		for (uint32_t i = 0; i < n; ++i) {
			out.nodes.push_back(road.nodes[i]);
			if (i + 1 == n) break;
			float last = road.along[i];
			const float b = road.along[i + 1];
			for (; m < marks.size() && marks[m] < b; ++m) {
				if (marks[m] - last < kMinLeg || b - marks[m] < kMinLeg) continue;
				last = marks[m];
				const float t = Fraction(road, i, marks[m]);
				const Node& na = road.nodes[i];
				const Node& nb = road.nodes[i + 1];
				Node node = na;
				node.point = Raw(road, i, marks[m]);
				node.left = na.left + (nb.left - na.left) * t;
				node.right = na.right + (nb.right - na.right) * t;
				node.pavedLeft = na.pavedLeft + (nb.pavedLeft - na.pavedLeft) * t;
				node.pavedRight = na.pavedRight + (nb.pavedRight - na.pavedRight) * t;
				node.heightTolerance = na.heightTolerance + (nb.heightTolerance - na.heightTolerance) * t;
				node.speedLimit = (std::min)(na.speedLimit, nb.speedLimit);
				node.passing = na.passing && nb.passing;
				out.nodes.push_back(node);
			}
		}
		//past what the bake reads as an unmeasured side the reach would be thrown away
		float along = 0;
		for (uint32_t i = 0; i < out.nodes.size(); ++i) {
			Node& node = out.nodes[i];
			if (i) along += std::hypot(node.point.x - out.nodes[i - 1].point.x, node.point.y - out.nodes[i - 1].point.y);
			float left, right;
			grown(along, left, right);
			node.left = (std::min)(node.left + left, kUnmeasuredSide - 1);
			node.right = (std::min)(node.right + right, kUnmeasuredSide - 1);
		}
		return Prepare(out);
	}

	namespace {
		//a road's segments by the square of kLinkSearch * 2 their middles stand in, so a point far from the road costs nothing
		struct Grid {
			std::unordered_map<int64_t, std::vector<uint32_t>> cells;
		};

		constexpr float kGridCell = 2 * kLinkSearch;

		int64_t GridKey(int64_t x, int64_t y) { return (x << 32) ^ (y & 0xFFFFFFFF); }

		void BuildGrid(const Road& road, Grid& grid)
		{
			grid.cells.clear();
			for (uint32_t i = 0; i + 1 < road.nodes.size(); ++i) {
				const Point& a = road.nodes[i].point;
				const Point& b = road.nodes[i + 1].point;
				int64_t x = (int64_t)std::floor((a.x + b.x) * .5f / kGridCell), y = (int64_t)std::floor((a.y + b.y) * .5f / kGridCell);
				grid.cells[GridKey(x, y)].push_back(i);
			}
		}

		//Find over the segments whose middles stand within a square of the point
		bool FindNear(const Road& road, const Grid& grid, Point at, float heading, Station& out, uint8_t& direction)
		{
			int64_t cx = (int64_t)std::floor(at.x / kGridCell), cy = (int64_t)std::floor(at.y / kGridCell);
			float best = kFar, bestAlong = 0;
			uint8_t bestDirection = 0;
			for (int64_t dx = -1; dx <= 1; ++dx)
				for (int64_t dy = -1; dy <= 1; ++dy) {
					auto it = grid.cells.find(GridKey(cx + dx, cy + dy));
					if (it == grid.cells.end()) continue;
					for (uint32_t i : it->second) {
						const Node& na = road.nodes[i];
						const Node& nb = road.nodes[i + 1];
						float t;
						float gap = SegmentDistance({at.x, at.y}, {na.point.x, na.point.y}, {nb.point.x, nb.point.y}, t);
						if (gap > kLinkSearch || gap >= best) continue;
						float segment = std::atan2(nb.point.x - na.point.x, nb.point.y - na.point.y);
						float ahead = std::fabs(Wrap(heading - segment)), back = std::fabs(Wrap(heading - segment - kPi));
						if (ahead > kFindAngle && back > kFindAngle) continue;
						float z = na.point.z + (nb.point.z - na.point.z) * t;
						if (std::fabs(at.z - z) > na.heightTolerance + (nb.heightTolerance - na.heightTolerance) * t + kHeightSlack) continue;
						best = gap;
						bestAlong = road.along[i] + t * (road.along[i + 1] - road.along[i]);
						bestDirection = ahead <= back ? 0 : 1;
					}
				}
			if (best == kFar) return false;
			out = At(road, bestAlong);
			out.across = (at.x - out.centre.x) * std::cos(out.heading) - (at.y - out.centre.y) * std::sin(out.heading);
			direction = bestDirection;
			return true;
		}
	}

	void Links(const Road* roads, uint32_t count, std::vector<Link>& out)
	{
		std::vector<Grid> grids(count);
		for (uint32_t i = 0; roads && i < count; ++i)
			if (roads[i].ready && Usable(roads[i])) BuildGrid(roads[i], grids[i]);
		out.clear();
		if (!roads) return;
		for (uint32_t j = 1; j < count; ++j) {
			const Road& secondary = roads[j];
			if (!secondary.ready || !Usable(secondary)) continue;
			for (uint32_t i = 0; i < j; ++i) {
				const Road& primary = roads[i];
				if (!primary.ready || !Usable(primary)) continue;
				Link run;
				bool open = false, located = false;
				uint32_t misses = 0;
				float hint = 0;
				auto close = [&]() {
					if (open && run.at.size() >= 2 && run.at.back() - run.at.front() >= kLinkRun) {
						run.begin = run.at.front();
						run.end = run.at.back();
						out.push_back(run);
					}
					open = false;
					run = Link{};
				};
				for (float a = 0;; a += kLinkStep) {
					a = (std::min)(a, secondary.length);
					Station here = At(secondary, a);
					Station there;
					bool found = located && Locate(primary, here.centre, hint, kLinkWindow, there);
					uint8_t way = 0;
					if (!found) {
						found = FindNear(primary, grids[i], here.centre, here.heading, there, way);
					} else way = std::fabs(Wrap(here.heading - there.heading)) <= kPi * .5f ? 0 : 1;
					located = found;
					bool shared = false;
					if (found) {
						hint = there.along;
						float turn = std::fabs(Wrap(here.heading - there.heading - (way ? kPi : 0.0f)));
						float lane = (std::min)(here.left + here.right, there.left + there.right) * .5f;
						float tolerance = (std::max)(kLinkFloor, kLinkShare * lane);
						shared = turn <= kLinkAngle && std::fabs(there.across) <= tolerance;
						//a run keeps one sense and its primary along moves with it
						if (shared && open) {
							bool sense = way == 1;
							float step = there.along - run.along.back();
							if (sense != run.reversed || (sense ? step > 0 : step < 0)) shared = false;
						}
					}
					if (!shared) {
						if (++misses > kLinkMisses) close();
					} else {
						misses = 0;
						if (!open) {
							open = true;
							run.secondary = j;
							run.primary = i;
							run.reversed = way == 1;
						}
						run.at.push_back(a);
						run.along.push_back(there.along);
						run.offset.push_back(there.across);
					}
					if (a >= secondary.length) break;
				}
				close();
			}
		}
	}

	bool ToPrimary(const Link& link, float along, float across, float& primaryAlong, float& primaryAcross)
	{
		if (link.at.size() < 2 || along < link.begin || along > link.end) return false;
		primaryAlong = Lookup(link.at, link.along, along);
		primaryAcross = Lookup(link.at, link.offset, along) + (link.reversed ? -across : across);
		return true;
	}

	bool ToSecondary(const Link& link, float along, float across, float& secondaryAlong, float& secondaryAcross)
	{
		if (link.at.size() < 2) return false;
		float lo = (std::min)(link.along.front(), link.along.back()), hi = (std::max)(link.along.front(), link.along.back());
		if (along < lo || along > hi) return false;
		secondaryAlong = Lookup(link.along, link.at, along);
		float shifted = across - Lookup(link.at, link.offset, secondaryAlong);
		secondaryAcross = link.reversed ? -shifted : shifted;
		return true;
	}
}
