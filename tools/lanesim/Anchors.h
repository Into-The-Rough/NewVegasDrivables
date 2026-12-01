#pragma once
#include "LaneRoad.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

//road features the scenarios place rides by: one wide spans, the widest straight, the closest pair of legs, the steepest climb
namespace Sim {
	constexpr float kWideWindow = 1500.0f;
	constexpr float kLegApart = 2000.0f; //along apart before two near points count as different legs
	constexpr float kLegHeight = 400.0f;
	constexpr float kClimbRun = 500.0f;
	constexpr float kClearOfBlockers = 300.0f; //a scenario stretch keeps the road statics this far from its ends, the reach a lease commits over
	constexpr float kRoadEndRoom = 4500.0f; //a scenario's span leaves this much road at either end
	constexpr float kKinkStep = 50.0f;
	constexpr float kTightestRadius = 450.0f; //a car at full lock, wheelbase 270 at 25 degrees is 580
	constexpr float kKinkMargin = 500.0f;

	struct Anchor {
		float begin = 0, end = 0;
		int direction = -1; //the way the feature favours, -1 for none
		uint32_t road = 0;
		bool ok = false;
	};

	//turns sharper than a car's lock takes, sampled every kKinkStep of the averaged centre line
	inline uint32_t Kinks(const Lanes::Road& road, float from, float to)
	{
		uint32_t count = 0;
		from = std::max(0.0f, from);
		to = std::min(road.length, to);
		float last = Lanes::At(road, from).heading;
		for (float s = from + kKinkStep; s <= to; s += kKinkStep) {
			float h = Lanes::At(road, s).heading;
			if (std::fabs(std::remainder(h - last, 6.2831853f)) > kKinkStep / kTightestRadius) ++count;
			last = h;
		}
		return count;
	}

	//a one wide span with room before and after it for the rides to start and finish, preferring one a car can steer
	//through and one clear of real blockers, in that order
	inline Anchor Narrow(const Lanes::Road& road, const std::string& pick, const std::vector<Lanes::Blocker>* blockers = nullptr)
	{
		Anchor a;
		std::vector<size_t> tiers[4];
		for (size_t k = 0; k < road.narrow.size(); ++k) {
			const Lanes::Span& n = road.narrow[k];
			if (n.begin < kRoadEndRoom || n.end > road.length - kRoadEndRoom) continue;
			bool smooth = !Kinks(road, n.begin - kKinkMargin, n.end + kKinkMargin);
			bool free = true;
			if (blockers)
				for (const Lanes::Blocker& b : *blockers)
					if (b.end > n.begin - kClearOfBlockers && b.begin < n.end + kClearOfBlockers) free = false;
			tiers[smooth && free ? 0 : smooth ? 1
					: free                    ? 2
											  : 3]
				.push_back(k);
		}
		const std::vector<size_t>* pool = nullptr;
		for (const auto& tier : tiers)
			if (!pool && !tier.empty()) pool = &tier;
		if (!pool) return a;
		auto length = [&](size_t k) {
			return road.narrow[k].end - road.narrow[k].begin;
		};
		size_t index = (*pool)[0];
		for (size_t k : *pool) {
			if (pick == "longest" && length(k) > length(index)) index = k;
			if (pick == "shortest" && length(k) < length(index)) index = k;
		}
		if (pick != "longest" && pick != "shortest" && pick != "first") index = (*pool)[std::min(pool->size() - 1, size_t(std::atoi(pick.c_str())))];
		a.begin = road.narrow[index].begin;
		a.end = road.narrow[index].end;
		a.ok = true;
		return a;
	}

	inline float Turn(const Lanes::Road& road, float from, float to)
	{
		float turn = 0;
		float last = Lanes::At(road, from).heading;
		for (float s = from + 100; s <= to; s += 100) {
			float h = Lanes::At(road, s).heading;
			turn += std::fabs(std::remainder(h - last, 6.2831853f));
			last = h;
		}
		return turn;
	}

	//the window whose narrowest point is widest, straight enough to read as a plain road and clear of every blocker by kClearOfBlockers
	inline Anchor Wide(const Lanes::Road& road, float& width, const std::vector<Lanes::Blocker>* blockers = nullptr)
	{
		Anchor a;
		width = 0;
		for (float s = 3000; s + kWideWindow + 3000 < road.length; s += 100) {
			bool clear = true;
			if (blockers)
				for (const Lanes::Blocker& b : *blockers)
					if (b.end > s - kClearOfBlockers && b.begin < s + kWideWindow + kClearOfBlockers) clear = false;
			if (!clear) continue;
			float narrowest = 1.0e9f;
			for (float t = s; t <= s + kWideWindow; t += 50) {
				Lanes::Station st = Lanes::At(road, t);
				narrowest = std::min(narrowest, st.left + st.right);
			}
			if (narrowest <= width || Turn(road, s, s + kWideWindow) > .35f) continue;
			width = narrowest;
			a.begin = a.end = s + kWideWindow * .5f;
			a.ok = true;
		}
		return a;
	}

	//two points of the road far apart along it but close on the ground, a hairpin's legs
	inline Anchor Legs(const Lanes::Road& road, float& gap)
	{
		Anchor a;
		gap = 1.0e9f;
		const size_t n = road.nodes.size();
		for (size_t i = 0; i < n; ++i)
			for (size_t j = i + 1; j < n; ++j) {
				if (road.along[j] - road.along[i] < kLegApart) continue;
				const Lanes::Point& p = road.nodes[i].point;
				const Lanes::Point& q = road.nodes[j].point;
				if (std::fabs(p.z - q.z) > kLegHeight) continue;
				float d = std::hypot(p.x - q.x, p.y - q.y);
				if (d < gap) {
					gap = d;
					a.begin = road.along[i];
					a.end = road.along[j];
					a.ok = true;
				}
			}
		return a;
	}

	inline Anchor Climb(const Lanes::Road& road, float& grade)
	{
		Anchor a;
		grade = 0;
		for (float s = 0; s + kClimbRun <= road.length; s += 50) {
			float rise = Lanes::At(road, s + kClimbRun).centre.z - Lanes::At(road, s).centre.z;
			float g = std::fabs(rise) / kClimbRun;
			if (g <= grade) continue;
			grade = g;
			a.begin = s;
			a.end = s + kClimbRun;
			a.direction = rise > 0 ? 0 : 1;
			a.ok = true;
		}
		return a;
	}

	inline void PrintInfo(const Lanes::Road& road, const char* name, const std::vector<Lanes::Blocker>& blockers)
	{
		float width, gap, grade;
		Anchor wide = Wide(road, width, &blockers), legs = Legs(road, gap), climb = Climb(road, grade);
		uint32_t usable = 0;
		for (size_t k = 0; k < road.narrow.size(); ++k) {
			const Lanes::Span& n = road.narrow[k];
			if (n.begin >= kRoadEndRoom && n.end <= road.length - kRoadEndRoom && !Kinks(road, n.begin - kKinkMargin, n.end + kKinkMargin)) ++usable;
		}
		float longest = 0, total = 0;
		for (const Lanes::Span& s : road.narrow) {
			longest = std::max(longest, s.end - s.begin);
			total += s.end - s.begin;
		}
		std::printf("{\"road\":\"%s\",\"kinks\":%u,\"length\":%.0f,\"nodes\":%u,\"narrow\":%u,\"narrowUsable\":%u,\"narrowLongest\":%.0f,\"narrowTotal\":%.0f,", name, Kinks(road, 0, road.length), road.length,
			unsigned(road.nodes.size()), unsigned(road.narrow.size()), usable, longest, total);
		std::printf("\"wide\":%.0f,\"wideAt\":%.0f,\"legGap\":%.0f,\"legA\":%.0f,\"legB\":%.0f,\"grade\":%.4f,\"climbAt\":%.0f,\"climbDirection\":%d}\n",
			wide.ok ? width : 0.0f, wide.begin, legs.ok ? gap : 0.0f, legs.begin, legs.end, grade, climb.begin, climb.direction);
	}
}
