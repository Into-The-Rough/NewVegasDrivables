#pragma once
#include "BodyDent.h"
#include <algorithm>

namespace TrackBelt {
	using BodyDent::Add;
	using BodyDent::Vector;
	constexpr unsigned kMaxPoints = 128;
	constexpr unsigned kEndStations = 3;
	constexpr unsigned kSpanStations = 5;
	constexpr unsigned kStations = 2 * kEndStations + kSpanStations;
	//links closer than this in the side view are one point of the run
	constexpr float kSameLink = 0.01f;

	struct Station {
		Vector point{}, tangent{}, outward{};
		bool sprung = false;
	};

	//lower convex chain of the loop seen from the side, tail to nose, at the belt's mean y
	inline unsigned LowerChain(const Vector* links, unsigned count, Vector (&chain)[kMaxPoints])
	{
		if (!links || count < 3 || count > kMaxPoints) return 0;
		Vector sorted[kMaxPoints];
		float low = links[0].z, high = low, y = 0;
		for (unsigned i = 0; i < count; i++) {
			if (!BodyDent::Finite(links[i])) return 0;
			low = (std::min)(low, links[i].z);
			high = (std::max)(high, links[i].z);
			y += links[i].y;
			sorted[i] = links[i];
		}
		if (high - low < 1) return 0;
		y /= count;
		std::sort(sorted, sorted + count, [](const Vector& a, const Vector& b) { return a.x < b.x || (a.x == b.x && a.z < b.z); });
		unsigned used = 0;
		for (unsigned i = 0; i < count; i++) {
			Vector p = {sorted[i].x, y, sorted[i].z};
			if (used && std::hypot(p.x - chain[used - 1].x, p.z - chain[used - 1].z) < kSameLink) continue;
			while (used > 1) {
				const Vector& a = chain[used - 2];
				const Vector& b = chain[used - 1];
				float cross = (b.x - a.x) * (p.z - a.z) - (b.z - a.z) * (p.x - a.x);
				if (cross > 0) break;
				used--;
			}
			chain[used++] = p;
		}
		return used >= 3 ? used : 0;
	}

	inline float Length(const Vector& a, const Vector& b)
	{
		return std::hypot(b.x - a.x, b.z - a.z);
	}

	//arc length from the tail to the run's point above x, negative off the run
	inline float ArcAt(const Vector* chain, unsigned count, float x)
	{
		float arc = 0;
		for (unsigned i = 0; i + 1 < count; i++) {
			const Vector& a = chain[i];
			const Vector& b = chain[i + 1];
			float length = Length(a, b);
			if (b.x > a.x && x >= a.x && x <= b.x) return arc + length * (x - a.x) / (b.x - a.x);
			arc += length;
		}
		return -1;
	}

	inline Station AtArc(const Vector* chain, unsigned count, float arc)
	{
		Station station;
		for (unsigned i = 0; i + 1 < count; i++) {
			float length = Length(chain[i], chain[i + 1]);
			if (length <= 0) continue;
			if (arc > length && i + 2 < count) {
				arc -= length;
				continue;
			}
			station.tangent = {(chain[i + 1].x - chain[i].x) / length, 0, (chain[i + 1].z - chain[i].z) / length};
			station.point = Add(chain[i], station.tangent, (std::max)(0.0f, (std::min)(arc, length)));
			station.outward = {station.tangent.z, 0, -station.tangent.x};
			break;
		}
		return station;
	}

	//thickness carries each station from the link centre out to the belt's running face
	inline unsigned Stations(const Vector* chain, unsigned count, float rear, float front, float thickness,
		Station (&out)[kStations])
	{
		if (!chain || count < 3 || !std::isfinite(rear) || !std::isfinite(front) || !std::isfinite(thickness)
			|| !(rear < front)) return 0;
		float total = 0;
		for (unsigned i = 0; i + 1 < count; i++) total += Length(chain[i], chain[i + 1]);
		float tail = ArcAt(chain, count, rear), nose = ArcAt(chain, count, front);
		if (!(tail > 0) || !(nose > tail) || !(total > nose)) return 0;
		unsigned used = 0;
		for (unsigned i = 0; i < kEndStations; i++) out[used++] = AtArc(chain, count, tail * i / kEndStations);
		for (unsigned i = 0; i < kSpanStations; i++) {
			out[used] = AtArc(chain, count, tail + (nose - tail) * i / (kSpanStations - 1));
			out[used++].sprung = true;
		}
		for (unsigned i = 1; i <= kEndStations; i++)
			out[used++] = AtArc(chain, count, nose + (total - nose) * i / kEndStations);
		for (Station& station : out) {
			station.point = Add(station.point, station.outward, thickness);
			if (!BodyDent::Finite(station.point)) return 0;
		}
		return used;
	}

	inline unsigned Run(const Vector* links, unsigned count, float rear, float front, float thickness,
		Station (&out)[kStations])
	{
		Vector chain[kMaxPoints];
		unsigned length = LowerChain(links, count, chain);
		return length ? Stations(chain, length, rear, front, thickness, out) : 0;
	}
}
