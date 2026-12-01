#include "nvse/GameAPI.h"
#include "AwardNotification.h"
#include "NativeUI.h"
#include "Hints.h"
#include <algorithm>

namespace Drivables::AwardNotification {
	void Draw(ImDrawList* draw, const ImVec2& display, const Card& card, bool pad)
	{
		using namespace MenuDraw;
		if (display.y <= 0 || display.x <= 0) return;
		Canvas canvas;
		canvas.scale = display.y / 960.f;
		float width = (std::min)(720.f, display.x / canvas.scale - 32.f);
		float x = (display.x / canvas.scale - width) * .5f, y = 124.f;
		float alpha = Clamp(card.alpha, 0, 1);
		NativeUI::BeginFrame(alpha, NativeUI::Pointer(), pad);
		NativeUI::SetLive(false);
		Filled(draw, canvas.Box(x, y, width, 184), Color(12, 20, 16, uint8_t(230 * alpha)));
		NativeUI::Rule(draw, canvas, x, y, width, .9f);
		NativeUI::Rule(draw, canvas, x, y + 184, width, .9f);
		NativeUI::RuleVertical(draw, canvas, x, y, 184, .9f);
		NativeUI::Text(draw, canvas, GameFonts::kGlowFutura, x + 24, y + 17, 25, NativeUI::Hud(), "DRIVABLES");
		NativeUI::Text(draw, canvas, GameFonts::kLarge, x + 210, y + 22, 19, NativeUI::Hud(.75f), "VEHICLE AWARDED");
		NativeUI::TextFit(draw, canvas, GameFonts::kGlowLarge, x + 24, y + 55, 38, width - 48, NativeUI::Hud(), card.name);
		NativeUI::TextFit(draw, canvas, GameFonts::kLarge, x + 24, y + 109, 22, width - 48, NativeUI::Hud(.9f), card.detail);
		char key[48], footer[64];
		Hints::MenuLabel(key, pad);
		snprintf(footer, sizeof(footer), "%s  /  GARAGE", key);
		NativeUI::Text(draw, canvas, GameFonts::kLarge, x + 24, y + 148, 18, NativeUI::Hud(.75f), footer);
	}
}
