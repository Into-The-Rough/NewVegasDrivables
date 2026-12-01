#pragma once

#include "MenuDraw.h"
#include "RecordsPolicy.h"
#include "RideControlsPolicy.h"

namespace Drivables::RecordsView
{
	//group headings and one row per record that applies to the ride, from line first, returns the rows drawn
	unsigned Draw(ImDrawList* draw, const MenuDraw::Canvas& canvas, float x, float y, float right,
		float rowHeight, unsigned maxRows, RideControls::Ride ride, UInt8 alpha,
		const RecordsPolicy::Sheet* sheet = nullptr, unsigned first = 0);
	unsigned LineCount(RideControls::Ride ride);
}
