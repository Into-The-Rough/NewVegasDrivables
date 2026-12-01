#include "nvse/GameObjects.h"
#include "DrivingHeadingStrip.h"
#include "DrivingHUD.h"
#include "HeadingStripPolicy.h"
#include "HudApi.h"
#include "Config.h"
#include "Log.h"
#include <cmath>

namespace Drivables::DrivingHeadingStrip
{
	static const char* const kTickTiles[HeadingStrip::kTicks] = {
		"hdgTick0", "hdgTick1", "hdgTick2", "hdgTick3", "hdgTick4",
		"hdgTick5", "hdgTick6", "hdgTick7", "hdgTick8" };
	static const char* const kLabelTiles[HeadingStrip::kLabels] = { "hdgLabel0", "hdgLabel1", "hdgLabel2" };

	//intercardinal letters sit a step back from the cardinals
	constexpr float kCardinalAlpha = 255.0f, kIntercardinalAlpha = 190.0f;

	static HeadingStrip::View s_drawn;
	static UInt8* s_panel = nullptr;
	static float s_degrees = -1;
	static bool s_shown = false, s_valid = false, s_missing = false;

	//0x555AD0 = TESObjectCELL north rotation thiscall, ExtraNorthRotation on interiors and 0 outside
	static float NorthRotation(TESObjectREFR* vehicle)
	{
		TESObjectCELL* cell = vehicle ? vehicle->parentCell : nullptr;
		if (!cell) return 0;
		float north = ((float(__thiscall*)(TESObjectCELL*))0x555AD0)(cell);
		return std::isfinite(north) ? north : 0;
	}

	static bool Changed(const HeadingStrip::Mark& a, const HeadingStrip::Mark& b)
	{
		return std::fabs(a.x - b.x) > 0.01f || std::fabs(a.alpha - b.alpha) > 0.001f
			|| a.major != b.major || a.label != b.label;
	}

	static bool Draw(UInt8* panel, const HeadingStrip::View& view)
	{
		bool complete = true;
		for (unsigned i = 0; i < HeadingStrip::kTicks; i++) {
			const HeadingStrip::Mark& mark = view.tick[i];
			if (s_valid && !Changed(mark, s_drawn.tick[i])) continue;
			UInt8* tile = HudTileChild(panel, kTickTiles[i]);
			if (!tile) { complete = false; continue; }
			TileFloat(tile, "_x", mark.x);
			TileFloat(tile, "alpha", mark.alpha * 255.0f);
			TileFloat(tile, "_major", mark.major ? 1.0f : 0);
		}
		for (unsigned i = 0; i < HeadingStrip::kLabels; i++) {
			const HeadingStrip::Mark& mark = view.label[i];
			if (s_valid && !Changed(mark, s_drawn.label[i])) continue;
			UInt8* tile = HudTileChild(panel, kLabelTiles[i]);
			if (!tile) { complete = false; continue; }
			if (!s_valid || mark.label != s_drawn.label[i].label)
				TileString(tile, "string", HeadingStrip::LabelText(mark.label));
			TileFloat(tile, "x", mark.x);
			TileFloat(tile, "alpha", mark.alpha * (mark.label % 2 ? kIntercardinalAlpha : kCardinalAlpha));
		}
		return complete;
	}

	void Update(TESObjectREFR* vehicle, const Config& config, float heading, bool mountComplete)
	{
		if (!vehicle || !mountComplete || !config.drivingHeadingStrip
			|| DrivingHUD::KeepsNativeCompass(config) || !std::isfinite(heading)) {
			Hide();
			return;
		}
		UInt8* root = HudRootTile();
		UInt8* panel = root ? HudTileChild(root, "vehHeadingStrip") : nullptr;
		if (!panel) {
			if (root && !s_missing) Log("hud: heading strip prefab missing (uio not installed?)");
			s_missing = root != nullptr;
			return;
		}
		s_missing = false;
		if (panel != s_panel) {
			Log("hud: heading strip ready");
			s_panel = panel;
			s_valid = false;
		}
		float degrees = HeadingStrip::Degrees(heading + NorthRotation(vehicle));
		if (!s_valid || degrees != s_degrees) {
			HeadingStrip::View view = HeadingStrip::Layout(degrees);
			s_valid = Draw(panel, view);
			s_drawn = view;
			s_degrees = degrees;
		}
		if (!s_shown) {
			TileFloat(panel, "visible", 1.0f);
			s_shown = true;
		}
	}

	void Hide()
	{
		if (!s_shown) return;
		UInt8* root = HudRootTile();
		if (!root) return;	//keep the flag so a later call retries the hide
		TileFloat(HudTileChild(root, "vehHeadingStrip"), "visible", 0);
		s_shown = false;
	}

	void Reset()
	{
		s_panel = nullptr;
		s_valid = false;
		s_degrees = -1;
	}
}
