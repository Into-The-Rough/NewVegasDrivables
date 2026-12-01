#pragma once

#include "AiSteering.h"
#include <cstring>

//the marks of a ride route: a mark is announced as the ride passes it, a stop mark has the ride pull up there for
//its wait or until it is sent on. engine-free, the route follower does the pulling up
namespace RouteMarks {
	using AiSteering::Mark;

	inline bool Stops(const Mark& mark) { return mark.wait != 0; }

	inline bool NameValid(const char* name)
	{
		size_t length = name ? strlen(name) : 0;
		if (!length || length >= sizeof Mark().name) return false;
		for (const char* c = name; *c; c++)
			if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-'))
				return false;
		return true;
	}

	//a later mark on a point already marked replaces it
	inline void Add(AiSteering::State& route, size_t point, const char* name, float wait)
	{
		Mark mark;
		mark.point = point;
		mark.wait = wait;
		for (size_t i = 0; i + 1 < sizeof mark.name && name[i]; i++) mark.name[i] = name[i];
		auto& list = route.marks.list;
		if (!list.empty() && list.back().point == point) list.back() = mark;
		else list.push_back(mark);
	}

	//the follower pulls up at the first stop still ahead
	inline void Aim(AiSteering::State& route)
	{
		const auto& marks = route.marks;
		route.stop = (size_t)-1;
		for (size_t i = marks.next; i < marks.list.size(); i++)
			if (Stops(marks.list[i])) {
				route.stop = marks.list[i].point;
				break;
			}
	}

	//a ride joining its route at the cursor has the marks behind it passed without a word
	inline void Join(AiSteering::State& route)
	{
		auto& marks = route.marks;
		marks.next = 0;
		while (marks.next < marks.list.size() && marks.list[marks.next].point < route.cursor) marks.next++;
		marks.clock = 0;
		marks.standing = marks.sentOn = false;
		route.standing = false;
		Aim(route);
	}

	//a ride resumed from a save: the marks it had passed, and the stop it stood at, which is not announced again
	inline void Resume(AiSteering::State& route, size_t passed, bool standing)
	{
		auto& marks = route.marks;
		marks.next = passed < marks.list.size() ? passed : marks.list.size();
		marks.clock = 0;
		marks.sentOn = false;
		marks.standing = standing && marks.next < marks.list.size() && Stops(marks.list[marks.next]);
		if (marks.standing && route.cursor > marks.list[marks.next].point) route.cursor = marks.list[marks.next].point;
		route.standing = false;
		Aim(route);
	}

	//the ride standing at a stop drives on, false when it stands at none
	inline bool SendOn(AiSteering::State& route)
	{
		if (!route.marks.standing) return false;
		route.marks.sentOn = true;
		return true;
	}

	//once a frame after the route follower: the stop's wait runs and a stop that is over is lifted
	inline void Step(AiSteering::State& route, float dt)
	{
		auto& marks = route.marks;
		if (marks.standing && marks.next < marks.list.size()) {
			const Mark& mark = marks.list[marks.next];
			if (route.standing && mark.wait > 0) marks.clock += dt;
			if (marks.sentOn || (mark.wait > 0 && marks.clock >= mark.wait)) {
				marks.standing = marks.sentOn = false;
				marks.clock = 0;
				marks.next++;
				route.standing = false;
			}
		} else marks.standing = false;
		Aim(route);
	}

	//the next mark the ride reached, null when none is left this frame. a mark passed is behind the route cursor,
	//a stop is reached once the ride stands at it, a route driven to its end has reached them all
	inline const Mark* Reached(AiSteering::State& route)
	{
		auto& marks = route.marks;
		if (marks.standing || marks.next >= marks.list.size()) return nullptr;
		const Mark& mark = marks.list[marks.next];
		bool ended = route.phase == AiSteering::kDone;
		if (Stops(mark) && !ended) {
			if (!route.standing || route.stop != mark.point) return nullptr;
			marks.standing = true;
			marks.clock = 0;
			marks.sentOn = false;
			return &mark;
		}
		if (!ended && route.cursor <= mark.point) return nullptr;
		marks.next++;
		return &mark;
	}
}
