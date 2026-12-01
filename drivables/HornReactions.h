#pragma once

class TESObjectREFR;
class PlayerCharacter;
namespace Drivables { struct Config; }

namespace Drivables::HornReactions
{
	void Init();
	void Reset();
	void OnHorn(TESObjectREFR* origin, PlayerCharacter* player, const Config& config);
}
