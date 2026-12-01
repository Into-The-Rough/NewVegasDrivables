#pragma once

class PlayerCharacter;

namespace Drivables
{
	void CornerMessage(const char* msg);
	void PlayerMessage(const char* msg);
	constexpr UInt32 kAddr_TileGetFloat = 0xA011B0;
	constexpr UInt32 kAddr_TileGetString = 0xA011F0;
	UInt8* HudRootTile();
	UInt8* HudTileChild(UInt8* tile, const char* name);
	void SetCrosshairVisible(bool visible);
	void SetPlayerControlFlags(PlayerCharacter* pc, UInt8 flags);
	void TileString(UInt8* tile, const char* trait, const char* text);
	void TileFloat(UInt8* tile, const char* trait, float value);
}
