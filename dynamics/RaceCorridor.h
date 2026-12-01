#pragma once
#include "RaceCore.h"

namespace RaceCorridor
{
	constexpr unsigned kMaxCells=384;
	constexpr float kCellSize=4096, kRefresh=.1f, kReleaseDelay=2;
	struct Coord {
		int x=0, y=0;
		bool operator==(const Coord& other) const { return x==other.x && y==other.y; }
	};
	inline Coord CellAt(const RaceCore::Point& p)
	{
		return {(int)std::floor(p.x/kCellSize),(int)std::floor(p.y/kCellSize)};
	}
	struct Plan {
		Coord cells[kMaxCells];
		unsigned count=0;
		bool full=false;
		void Add(Coord cell)
		{
			for (unsigned i=0;i<count;++i) if (cells[i]==cell) return;
			if (count==kMaxCells) { full=true; return; }
			cells[count++]=cell;
		}
		void Around(const RaceCore::Point& p)
		{
			Coord c=CellAt(p);
			Add(c);
			for (int x=-1;x<=1;++x) for (int y=-1;y<=1;++y) Add({c.x+x,c.y+y});
		}
	};
	inline Plan Build(const RaceCore::Track& track, float distance, float topSpeed)
	{
		Plan plan;
		if (!track.count || !std::isfinite(track.length) || track.length<=0
			|| !std::isfinite(distance) || !std::isfinite(topSpeed)) { plan.full=true; return plan; }
		float speed=RaceCore::Clamp(topSpeed,0,48);
		//include the controller's stopping horizon and another cell for load latency.
		float ahead=(std::max)(8192.0f,speed*speed*RaceCore::kUnits/10+4096);
		plan.Around(RaceCore::At(track,distance).p);
		for (float d=1024;d<ahead+1024;d+=1024) plan.Around(RaceCore::At(track,distance+d).p);
		for (float d=-1024;d>=-4096;d-=1024) plan.Around(RaceCore::At(track,distance+d).p);
		return plan;
	}
}
