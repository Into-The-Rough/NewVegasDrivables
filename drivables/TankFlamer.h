#pragma once

class TESObjectREFR;
class PlayerCharacter;

namespace Drivables
{
	struct Config;
	namespace TankFlamer
	{
		bool Update(TESObjectREFR*& vehicle, PlayerCharacter*& player, const Config& config,
			float dt, bool held, bool allowed);
		void BeginPlayer();
		void Stop();
		float Heat();
		bool Overheated();
	}
}
