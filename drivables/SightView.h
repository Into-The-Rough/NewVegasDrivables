#pragma once

class PlayerCharacter;
class TESObjectREFR;
class NiAVObject;
struct ImDrawList;
struct ImVec2;
namespace Drivables { struct Config; }

//first person from an authored periscope, and a gunner sight on the gun while aim is held
namespace Drivables::SightView
{
	enum class Mode { None, Periscope, Gunner };

	//places the camera and holds the periscope arc, None hands first person back to the head eye
	Mode Update(bool eligible, PlayerCharacter* player, NiAVObject* camera, TESObjectREFR* vehicle,
		const Config& config, float heading, bool aimHeld);
	//the engine reads the look before the camera hook, so the arc is also held ahead of the camera update
	void HoldLook(PlayerCharacter* player, const Config& config, float heading);
	Mode Current();
	bool HasGunSight(const Config& config);
	void Reset();
	void Draw(ImDrawList* draw, const ImVec2& display);
}
