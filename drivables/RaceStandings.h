#pragma once

#include "Racing.h"

struct ImDrawList;
struct ImVec2;

//the live running order down the left of the hud, rows slide as places change
namespace Drivables::RaceStandings
{
	struct View
	{
		Racing::StandingRow rows[RaceCore::kRacers];
		unsigned count = 0, lap = 0, laps = 0;
	};

	bool Collect(View& view);
	void Draw(ImDrawList* draw, const ImVec2& display, const View& view, bool pad);
}
