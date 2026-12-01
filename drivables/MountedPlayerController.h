#pragma once

class PlayerCharacter;
namespace Drivables::MountedPlayerController
{
	void Hold(PlayerCharacter* player, const char* phase = nullptr);
	void Restore(PlayerCharacter* player, const char* phase);
	void Log(const char* phase, PlayerCharacter* player);
	bool Owned();
}
