#pragma once

class TESObjectREFR;

namespace Drivables::TravelStop
{
	//unit normal of the plane under four fresh probe hits, false off the ground or on a wall
	bool GroundNormal(float front, float rear, float half, float out[3]);
	void Apply(TESObjectREFR* veh, float dt, float front, float rear, float half);
}
