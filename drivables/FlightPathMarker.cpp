#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "PostFx.h"
#include "ThermalView.h"
#include "FlightPathMarker.h"

namespace Drivables
{
	UInt8* HudRootTile();
	UInt8* HudTileChild(UInt8* tile, const char* name);
	void TileFloat(UInt8* tile, const char* trait, float v);
}

namespace Drivables::FlightPathMarker
{
	constexpr float kHudHeight = 960.0f;	//virtual ui height, width follows the aspect
	constexpr float kHalf = 24.0f;

	static bool s_shown = false;

	static UInt8* MarkerTile() { return HudTileChild(HudRootTile(), "vehFlightPath"); }

	static void Visible(bool show)
	{
		if (s_shown == show) return;
		s_shown = show;
		if (UInt8* tile = MarkerTile()) TileFloat(tile, "visible", show ? 1.0f : 0);
	}

	void Show(const NiVector3& point)
	{
		UInt8* tile = MarkerTile();
		float sx, sy;
		unsigned w = 0, h = 0;
		if (!tile || !ThermalView::WorldToScreen(point, &sx, &sy) || sx < 0 || sx > 1.0f
			|| sy < 0 || sy > 1.0f || !PostFx::ScreenSize(&w, &h) || !h) {
			Visible(false);
			return;
		}
		Visible(true);
		TileFloat(tile, "x", sx * kHudHeight * (float)w / (float)h - kHalf);
		TileFloat(tile, "y", sy * kHudHeight - kHalf);
	}

	void Hide() { Visible(false); }

	void Reset()
	{
		s_shown = true;
		Visible(false);
	}
}
