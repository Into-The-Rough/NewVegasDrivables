#include "nvse/GameObjects.h"
#include "FixedWingGunSight.h"
#include <cmath>
#include "ThermalView.h"

namespace Drivables
{
	UInt8* HudRootTile();
	UInt8* HudTileChild(UInt8* tile, const char* name);
	void TileFloat(UInt8* tile, const char* trait, float value);
}

namespace Drivables::FixedWingGunSight
{
	void Hide()
	{
		if (UInt8* tile = HudTileChild(HudRootTile(), "vehFixedWingGunSight"))
			TileFloat(tile, "visible", 0);
	}

	void Show(const NiVector3* point)
	{
		UInt8* tile = HudTileChild(HudRootTile(), "vehFixedWingGunSight");
		float x, y;
		if (!tile) return;
		if (!point || !ThermalView::WorldToScreen(*point, &x, &y) || x<0 || x>1 || y<0 || y>1
			|| !std::isfinite(x) || !std::isfinite(y)) {
			TileFloat(tile, "visible", 0);
			return;
		}
		TileFloat(tile, "_sx", x);
		TileFloat(tile, "_sy", y);
		TileFloat(tile, "visible", 1);
	}
}
