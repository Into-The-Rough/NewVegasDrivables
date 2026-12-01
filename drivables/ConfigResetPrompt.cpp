#include "nvse/GameAPI.h"
#include "ConfigResetPrompt.h"

namespace Drivables::ConfigResetPrompt {
	using namespace NativeUI;
	using ResetPromptPolicy::Choice;

	constexpr float kX = 400, kY = 250, kW = 800, kH = 390;
	constexpr float kButtonW = 236, kButtonH = 58, kButtonGap = 18;

	Choice Draw(ImDrawList* draw, const Canvas& canvas, const ImVec2& display, Choice focus)
	{
		SetLive(true);
		Backdrop(draw, display, 0.6f);
		Panel(draw, canvas, kX, kY, kW, kH);
		Text(draw, canvas, GameFonts::kGlowFutura, kX + 34, kY + 18, 44, Hud(1), "START FRESH");
		TextWrapped(draw, canvas, GameFonts::kLarge, kX + 36, kY + 84, 22, 29, kW - 70, Hud(0.85f),
			"Reset settings puts every setting on this page, your keys and pad buttons, and the traveller and traffic "
			"options back to the defaults and saves them. Garage tuning and camera views stay.\n\n"
			"Reset tips turns tips on and shows every tip again as you ride.");
		const char* labels[(unsigned)Choice::Count] = {"RESET SETTINGS", "RESET TIPS", "CANCEL"};
		Choice clicked = Choice::Count;
		for (unsigned i = 0; i < (unsigned)Choice::Count; i++) {
			float x = kX + 34 + i * (kButtonW + kButtonGap);
			if (Button(draw, canvas, x, kY + kH - 130, kButtonW, kButtonH, labels[i], true, (unsigned)focus == i)) clicked = (Choice)i;
		}
		TextFit(draw, canvas, GameFonts::kLarge, kX + 34, kY + kH - 50, 18, kW - 68, Hud(0.5f),
			PadGlyphs() ? "Stick or D-pad to choose, A to confirm, B cancels." : "Mouse or arrows to choose, Enter to confirm, Esc cancels.");
		return clicked;
	}
}
