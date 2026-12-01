#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "PostFx.h"
#include "ThermalView.h"
#include "CourseMarker.h"
#include <cmath>
#include <cstring>

namespace Drivables
{
	UInt8* HudRootTile();
	UInt8* HudTileChild(UInt8* tile, const char* name);
	void TileFloat(UInt8* tile, const char* trait, float v);
	void TileString(UInt8* tile, const char* trait, const char* s);
}

namespace Drivables::CourseMarker
{
	constexpr float kHudHeight = 960.0f;	//virtual ui height, width follows the aspect
	constexpr float kHalf = 20.0f;
	//how far in from the screen edge a pinned symbol sits, room for its label on the right
	constexpr float kEdge = 32.0f, kLabelRoom = 120.0f;

	static bool s_shown = false;
	static char s_label[32] = {};

	static UInt8* MarkerTile() { return HudTileChild(HudRootTile(), "vehCourseMarker"); }

	static void Visible(bool show)
	{
		if (s_shown == show) return;
		s_shown = show;
		if (UInt8* tile = MarkerTile()) TileFloat(tile, "visible", show ? 1.0f : 0);
	}

	void Show(const NiVector3& point, const char* label)
	{
		UInt8* tile = MarkerTile();
		float sx, sy;
		bool ahead = false;
		unsigned w = 0, h = 0;
		if (!tile || !label || !ThermalView::WorldToView(point, &sx, &sy, &ahead) || !PostFx::ScreenSize(&w, &h) || !h) {
			Visible(false);
			return;
		}
		float width = kHudHeight * (float)w / (float)h;
		float x = sx * width, y = sy * kHudHeight;
		float left = kEdge, right = width - kEdge - kLabelRoom, top = kEdge, bottom = kHudHeight - kEdge;
		if (!ahead || x < left || x > right || y < top || y > bottom) {
			//off screen: slide in from the middle along the way to it until it meets the inset edge
			float cx = (left + right) * 0.5f, cy = (top + bottom) * 0.5f;
			float dx = x - cx, dy = y - cy;
			if (std::fabs(dx) < 1 && std::fabs(dy) < 1) dy = 1;
			float reach = (std::min)(std::fabs(dx) > 0 ? (right - cx) / std::fabs(dx) : 1e9f,
				std::fabs(dy) > 0 ? (bottom - cy) / std::fabs(dy) : 1e9f);
			x = cx + dx * reach;
			y = cy + dy * reach;
		}
		Visible(true);
		TileFloat(tile, "x", x - kHalf);
		TileFloat(tile, "y", y - kHalf);
		if (std::strcmp(label, s_label)) {
			strncpy_s(s_label, label, _TRUNCATE);
			TileString(HudTileChild(tile, "courseMarkerText"), "string", s_label);
		}
	}

	void Hide() { Visible(false); }

	void Reset()
	{
		s_shown = true;
		s_label[0] = 0;
		Visible(false);
	}
}
