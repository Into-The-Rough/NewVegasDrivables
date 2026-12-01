#pragma once

namespace HorseHoofSurface
{
	enum Effect : unsigned { kDust, kSnow, kSplash, kCount };
	inline bool Snow(unsigned landTextureID)
	{
		//vanilla ltex records; collision material alone labels these dirt or stone
		switch (landTextureID) {
			case 0x00143ABF: case 0x00143AC0: case 0x00143AC1:
			case 0x00143AC2: case 0x00143AC3: case 0x00143AC4:
			case 0x00143AC5: case 0x00143AC6: case 0x001446D8: return true;
			default: return false;
		}
	}
}
