#pragma once

struct NiVector3;

//where a hand-flown plane is actually going, drawn as a hud symbol the way a visual objective is
namespace Drivables::FlightPathMarker
{
	//point in game units
	void Show(const NiVector3& point);
	void Hide();
	void Reset();
}
