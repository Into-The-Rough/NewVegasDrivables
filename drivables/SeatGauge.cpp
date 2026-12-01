#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/NativeUI.h"
#include "drivables/SeatGauge.h"
#include <cstdio>
#include <cstring>

namespace Drivables::SeatGauge {
	static bool s_shown = false;
	static float s_hull = -1.0f;
	static char s_gun[48] = "";

	void Show(float hull, const char* gun)
	{
		s_shown = hull >= 0 || (gun && *gun);
		s_hull = hull > 1.0f ? 1.0f : hull;
		strncpy_s(s_gun, gun ? gun : "", _TRUNCATE);
	}

	void Hide() { s_shown = false; }

	bool Visible() { return s_shown; }

	void Draw(ImDrawList* draw, const ImVec2& display)
	{
		using namespace NativeUI;
		if (!draw || !s_shown) return;
		BeginFrame(1, Pointer(), false);
		SetLive(false);
		Canvas canvas;
		canvas.scale = display.y / 960.0f;
		float rows = (s_hull >= 0 ? 1.0f : 0) + (s_gun[0] ? 1.0f : 0);
		float right = display.x / canvas.scale - 40, x = right - 230, y = 330, row = y + 12;
		Frame(draw, canvas, x, y, 230, 16 + rows * 30 + (s_hull >= 0 ? 10 : 0), 0.75f);
		if (s_hull >= 0) {
			char line[16];
			sprintf_s(line, "%.0f%%", s_hull * 100.0f);
			float alpha = s_hull < kLow ? 1.0f : 0.75f;
			Text(draw, canvas, GameFonts::kLarge, x + 14, row, 17, Hud(0.6f * alpha), "HULL");
			Text(draw, canvas, GameFonts::kLarge, right - 14, row, 19, Hud(alpha), line, Align::Right);
			row += 30;
			Rule(draw, canvas, x + 14, row - 4, 202, 0.25f);
			Rule(draw, canvas, x + 14, row - 4, 202 * s_hull, 1.0f);
			row += 10;
		}
		if (s_gun[0]) {
			Text(draw, canvas, GameFonts::kLarge, x + 14, row, 17, Hud(0.45f), "GUN");
			Text(draw, canvas, GameFonts::kLarge, right - 14, row, 19, Hud(0.75f), s_gun, Align::Right);
		}
	}
}
