#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace RoadLaneGeometry {
	constexpr float kWindow = 100.0f;
	constexpr uint32_t kMaxSegments = 64;
	//a separation check traces its lane at this step, checks a box at least this often along it, and at most this many
	constexpr float kTraceStep = 8.0f, kCheckAlong = 50.0f;
	constexpr uint32_t kMaxTrace = 256, kMaxChecks = 128;

	struct Vec { float x, y; };

	struct Span {
		float begin = 0, end = 0;
		uint32_t first = 0, last = 0;
		bool singleFile = false;
	};

	template<class Route>
	using Point = std::decay_t<decltype(std::declval<Route>().nodes[0].point)>;

	inline float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y; }

	inline float Cross(Vec a, Vec b) { return a.x * b.y - a.y * b.x; }

	inline Vec Sub(Vec a, Vec b) { return {a.x - b.x, a.y - b.y}; }

	template<class Route>
	inline uint32_t Segment(const Route& route, float along)
	{
		auto next = std::upper_bound(route.distance.begin(), route.distance.end(), along) - route.distance.begin();
		return next < 1 ? 0 : (std::min)(uint32_t(next - 1), uint32_t(route.nodes.size() - 2));
	}

	template<class Route>
	inline Point<Route> Centre(const Route& route, float along)
	{
		uint32_t i = RoadLaneGeometry::Segment(route, along);
		const auto& a = route.nodes[i].point;
		const auto& b = route.nodes[i + 1].point;
		float t = (along - route.distance[i]) / (route.distance[i + 1] - route.distance[i]);
		return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
	}

	template<class Route>
	inline Point<Route> At(const Route& route, float along, float offset, bool smoothCentre = false)
	{
		along = (std::max)(0.0f, (std::min)(along, route.distance.back()));
		auto point = RoadLaneGeometry::Centre(route, along);
		if (!offset && !smoothCentre) return point;
		float first = along - kWindow, last = along + kWindow;
		auto a = RoadLaneGeometry::Centre(route, first), b = RoadLaneGeometry::Centre(route, last);
		float dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
		if (!(length > 1.0f)) return point;
		//accumulated about the point itself, world-sized coordinates times float spans would leave visible noise
		double x = 0, y = 0;
		uint32_t next = RoadLaneGeometry::Segment(route, first) + 1;
		for (uint32_t count = 0; first < last && count < kMaxSegments; ++count) {
			float end = next < route.distance.size() ? (std::min)(last, route.distance[next]) : last;
			a = RoadLaneGeometry::Centre(route, first);
			b = RoadLaneGeometry::Centre(route, end);
			x += ((double(a.x) - point.x) + (double(b.x) - point.x)) * .5 * (double(end) - first);
			y += ((double(a.y) - point.y) + (double(b.y) - point.y)) * .5 * (double(end) - first);
			first = end;
			++next;
		}
		if (first < last) return point;
		//local averaging removes waypoint-normal jumps without changing the authored corridor
		point.x = float(point.x + x / (2 * kWindow) + dy / length * offset);
		point.y = float(point.y + y / (2 * kWindow) - dx / length * offset);
		return point;
	}

	template<class Route>
	inline float Room(const Route& route, uint32_t first, uint32_t last, float halfWidth, float margin)
	{
		float room = route.nodes[first].halfWidth - halfWidth - margin;
		for (uint32_t i = first + 1; i <= last + 1; ++i)
			room = (std::min)(room, route.nodes[i].halfWidth - halfWidth - margin);
		return (std::max)(0.0f, room);
	}

	template<class Route>
	inline float Offset(const Route& route, uint32_t first, uint32_t last, float halfWidth,
		float margin = 15, float preferred = 100, float gap = 30)
	{
		float room = RoadLaneGeometry::Room(route, first, last, halfWidth, margin);
		float halfRoad = room + halfWidth + margin;
		float desired = (std::min)(halfRoad * .5f, (std::max)(preferred, halfWidth + gap));
		return (std::min)(room, desired);
	}

	inline float PointDistance(Vec point, Vec a, Vec b)
	{
		Vec leg = Sub(b, a), delta = Sub(point, a);
		float length = Dot(leg, leg);
		float t = length > 0 ? (std::max)(0.0f, (std::min)(1.0f, Dot(delta, leg) / length)) : 0;
		float x = delta.x - leg.x * t, y = delta.y - leg.y * t;
		//double intermediates keep finite float squares in range
		return std::isfinite(x) && std::isfinite(y)
			? float(std::sqrt(double(x) * x + double(y) * y))
			: std::hypot(x, y);
	}

	inline float Distance(Vec from, Vec to, Vec a, Vec b)
	{
		Vec leg = Sub(b, a), move = Sub(to, from), delta = Sub(a, from);
		float denominator = Cross(move, leg);
		if (std::fabs(denominator) > 1.0e-6f) {
			float t = Cross(delta, leg) / denominator, u = Cross(delta, move) / denominator;
			if (t >= 0 && t <= 1 && u >= 0 && u <= 1) return 0;
		}
		return (std::min)((std::min)(PointDistance(from, a, b), PointDistance(to, a, b)),
			(std::min)(PointDistance(a, from, to), PointDistance(b, from, to)));
	}

	template<class Route>
	inline bool Right(const Route& route, uint32_t first, uint32_t last, Vec point)
	{
		float nearest = 1.0e9f, side = 0;
		for (uint32_t i = first; i <= last; ++i) {
			const auto& p = route.nodes[i].point;
			const auto& q = route.nodes[i + 1].point;
			Vec a{p.x, p.y}, b{q.x, q.y};
			float gap = PointDistance(point, a, b);
			if (gap < nearest) {
				nearest = gap;
				side = Cross(Sub(point, a), Sub(b, a));
			}
		}
		return side > 0;
	}

	struct Box {
		Vec center, forward;
		float width, length;
	};

	inline Vec Corner(const Box& box, float forward, float right)
	{
		return {box.center.x + box.forward.x * forward + box.forward.y * right,
			box.center.y + box.forward.y * forward - box.forward.x * right};
	}

	inline bool Contains(const Box& box, Vec point)
	{
		Vec delta = Sub(point, box.center);
		return std::fabs(Dot(delta, box.forward)) <= box.length
			&& std::fabs(Cross(delta, box.forward)) <= box.width;
	}

	template<class Route>
	inline bool Inside(const Route& route, uint32_t first, uint32_t last, const Box& box,
		float margin, uint32_t depth = 0)
	{
		Vec corners[4] = {Corner(box, -box.length, -box.width), Corner(box, -box.length, box.width),
			Corner(box, box.length, box.width), Corner(box, box.length, -box.width)};
		for (uint32_t i = first; i <= last; ++i) {
			const auto& p = route.nodes[i].point;
			const auto& q = route.nodes[i + 1].point;
			float radius = (std::min)(route.nodes[i].halfWidth, route.nodes[i + 1].halfWidth) - margin;
			bool inside = radius > 0;
			for (Vec corner : corners)
				inside = inside && PointDistance(corner, {p.x, p.y}, {q.x, q.y}) <= radius;
			if (inside) return true;
		}
		if (depth == 6) return false;
		Box a = box, b = box;
		if (box.length >= box.width) {
			a.length = b.length = box.length * .5f;
			a.center = Corner(box, -a.length, 0);
			b.center = Corner(box, b.length, 0);
		} else {
			a.width = b.width = box.width * .5f;
			a.center = Corner(box, 0, -a.width);
			b.center = Corner(box, 0, b.width);
		}
		//each accepted cell is inside one convex corridor, including its interior
		return RoadLaneGeometry::Inside(route, first, last, a, margin, depth + 1)
			&& RoadLaneGeometry::Inside(route, first, last, b, margin, depth + 1);
	}

	template<class Route>
	inline bool Fits(const Route& route, uint32_t first, uint32_t last, const Box& box,
		float margin, bool rightOnly)
	{
		if (last < first || last - first >= kMaxSegments) return false;
		if (rightOnly) {
			Vec corners[4] = {Corner(box, -box.length, -box.width), Corner(box, -box.length, box.width),
				Corner(box, box.length, box.width), Corner(box, box.length, -box.width)};
			for (Vec corner : corners)
				if (!RoadLaneGeometry::Right(route, first, last, corner)) return false;
			for (uint32_t i = first; i <= last; ++i) {
				const auto& p = route.nodes[i].point;
				const auto& q = route.nodes[i + 1].point;
				Vec a{p.x, p.y}, b{q.x, q.y};
				if (Contains(box, a) || Contains(box, b)) return false;
				for (uint32_t edge = 0; edge < 4; ++edge)
					if (Distance(corners[edge], corners[(edge + 1) % 4], a, b) < margin) return false;
			}
		}
		return RoadLaneGeometry::Inside(route, first, last, box, margin);
	}

	template<class Route>
	inline bool Separated(const Route& route, uint32_t segment, float halfWidth, float halfLength,
		float offset, float margin = 15)
	{
		if (!(halfWidth > 0) || !(halfLength >= 0) || !(margin >= 0) || !(offset >= halfWidth + margin)
			|| !std::isfinite(halfWidth + halfLength + offset + margin)) return false;
		float start = route.distance[segment], end = route.distance[segment + 1];
		if (!(end - start <= kMaxTrace * kTraceStep)) return false;
		float reach = halfLength + halfWidth + 2 * kWindow;
		uint32_t first = RoadLaneGeometry::Segment(route, start - reach), last = RoadLaneGeometry::Segment(route, end + reach);
		if (last - first >= kMaxSegments) return false;
		//the averaged lane runs parallel to the chord its average is taken over
		auto pose = [&](float along, Vec& centre, Vec& direction) {
			auto p = RoadLaneGeometry::At(route, along, offset);
			auto wa = RoadLaneGeometry::Centre(route, along - kWindow), wb = RoadLaneGeometry::Centre(route, along + kWindow);
			auto ca = RoadLaneGeometry::Centre(route, along - 1), cb = RoadLaneGeometry::Centre(route, along + 1);
			direction = {wb.x - wa.x, wb.y - wa.y};
			float length = std::hypot(direction.x, direction.y);
			if (!(length > 1.0f) || Dot(direction, {cb.x - ca.x, cb.y - ca.y}) <= 0) return false;
			centre = {p.x, p.y};
			direction = {direction.x / length, direction.y / length};
			return true;
		};
		//the lane is traced finely and a box checked wherever its points have travelled far since the last, each box grown
		//by half the travel on either side of it, so the swept footprint is covered however sharply the lane turns
		float radius = std::hypot(halfWidth, halfLength);
		Vec centres[kMaxChecks], directions[kMaxChecks];
		float along[kMaxChecks + 1] = {}, across[kMaxChecks + 1] = {};
		uint32_t checks = 0;
		Vec centre, direction, previous, heading;
		if (!pose(start, centre, direction)) return false;
		centres[checks] = previous = centre;
		directions[checks++] = heading = direction;
		uint32_t steps = (std::max)(1u, uint32_t(std::ceil((end - start) / kTraceStep)));
		float travelAlong = 0, travelAcross = 0;
		for (uint32_t step = 1; step <= steps; ++step) {
			if (!pose(start + (end - start) * step / steps, centre, direction)) return false;
			Vec move = Sub(centre, previous);
			float turn = radius * std::atan2(std::fabs(Cross(heading, direction)), Dot(heading, direction));
			travelAlong += std::fabs(Dot(move, heading)) + turn;
			travelAcross += std::fabs(Cross(move, heading)) + turn;
			previous = centre;
			heading = direction;
			if (travelAlong < kCheckAlong && travelAcross < margin && step < steps) continue;
			if (checks == kMaxChecks) return false;
			along[checks] = travelAlong;
			across[checks] = travelAcross;
			centres[checks] = centre;
			directions[checks++] = direction;
			travelAlong = travelAcross = 0;
		}
		for (uint32_t i = 0; i < checks; ++i) {
			float grownAlong = (std::max)(along[i], along[i + 1]) * .5f, grownAcross = (std::max)(across[i], across[i + 1]) * .5f;
			if (!RoadLaneGeometry::Fits(route, first, last,
					{centres[i], directions[i], halfWidth + grownAcross, halfLength + grownAlong}, margin, true)) return false;
		}
		return true;
	}

	template<class Route>
	inline Span Conflict(const Route& route, uint32_t first, uint32_t last, float halfWidth,
		float halfLength, float offset, float margin = 15)
	{
		for (uint32_t i = first; i <= last; ++i)
			if (!RoadLaneGeometry::Separated(route, i, halfWidth, halfLength, offset, margin))
				return {route.distance[i], route.distance[i + 1], i, i, true};
		return {};
	}
}
