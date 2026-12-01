#pragma once
#include <cmath>

namespace Drivables::HordePickupPolicy
{
	enum Kind : unsigned { Repair, Boost, Wipeout, Cryo, Pyro, Count };
	constexpr float kBoostSeconds=8, kRadius=180, kLifetime=35;
	constexpr float kFirst[Count]={8,18,60,30,42}, kInterval[Count]={25,30,85,40,50};
	struct Point { float x=0, y=0, z=0; };
	struct Slot { Point at; float ready=0, expires=0; bool live=false; };
	struct State {
		Slot slots[Count];
		float clock=0, boost=0;
		Point previous;
		bool sampled=false;
	};
	inline State Begin()
	{
		State state;
		for (unsigned i=0; i<Count; ++i) state.slots[i].ready=kFirst[i];
		return state;
	}
	inline float Distance2(Point a, Point b)
	{
		float x=a.x-b.x, y=a.y-b.y, z=a.z-b.z;
		return x*x+y*y+z*z;
	}
	inline bool Crossed(Point from, Point to, Point at)
	{
		float length=Distance2(from,to);
		if (!std::isfinite(length)) return false;
		//teleports must not collect everything along the old-to-new path.
		if (length>2048*2048) from=to;
		Point delta{to.x-from.x,to.y-from.y,to.z-from.z};
		length=Distance2(from,to);
		float t=length>0 ? ((at.x-from.x)*delta.x+(at.y-from.y)*delta.y+(at.z-from.z)*delta.z)/length : 0;
		t=t<0 ? 0 : t>1 ? 1 : t;
		return Distance2({from.x+delta.x*t,from.y+delta.y*t,from.z+delta.z*t},at)<=kRadius*kRadius;
	}
	inline unsigned Step(State& state, float dt, Point car)
	{
		if (!std::isfinite(dt) || dt<=0) return 0;
		state.clock+=dt;
		state.boost=state.boost>dt ? state.boost-dt : 0;
		unsigned collected=0;
		for (unsigned i=0; i<Count; ++i) {
			auto& slot=state.slots[i];
			if (!slot.live) continue;
			if (state.clock>=slot.expires || Distance2(car,slot.at)>5000*5000) slot.live=false;
			else if (Crossed(state.sampled ? state.previous : car,car,slot.at)) {
				slot.live=false;
				collected |= 1u<<i;
				if (i==Boost) state.boost=kBoostSeconds;
			}
			if (!slot.live) slot.ready=state.clock+kInterval[i];
		}
		state.previous=car; state.sampled=true;
		return collected;
	}
	inline void Place(State& state, unsigned kind, Point at)
	{
		state.slots[kind]={at,0,state.clock+kLifetime,true};
	}
}
