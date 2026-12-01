#pragma once
#include "../dynamics/HoopRim.h"

class TESObjectREFR;
class TESForm;

//the Thunderdome hoops near the player's plane: their own collision is ghosted for every hull and
//HoopRim pushes back instead
namespace Drivables::StuntRims
{
	constexpr unsigned kMost = 10;
	void Update(TESObjectREFR* vehicle, float dt);
	unsigned Rings(HoopRim::Ring* out, unsigned most);
	bool IsHoop(const TESForm* base);
	//havok thread: a published hoop body
	bool Ghost(const void* body);
}
