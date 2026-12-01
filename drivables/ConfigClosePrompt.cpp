#include "nvse/GameAPI.h"
#include "ConfigClosePrompt.h"

namespace Drivables::ConfigClosePrompt {
	using namespace NativeUI;
	using ClosePromptPolicy::Choice;

	constexpr float kX = 430, kY = 270, kW = 740, kH = 350;
	constexpr float kButtonW = 212, kButtonH = 58, kButtonGap = 18;

	Choice Draw(ImDrawList* draw, const Canvas& canvas, const ImVec2& display, Choice focus)
	{
		SetLive(true);
		Backdrop(draw, display, 0.6f);
		Panel(draw, canvas, kX, kY, kW, kH);
		Text(draw, canvas, GameFonts::kGlowFutura, kX + 34, kY + 18, 44, Hud(1), "UNSAVED CHANGES");
		TextWrapped(draw, canvas, GameFonts::kLarge, kX + 36, kY + 84, 22, 29, kW - 70, Hud(0.85f),
			"Some settings changed since the last APPLY. Apply saves them now, Discard drops them, Cancel goes back to the menu.");
		const char* labels[(unsigned)Choice::Count] = {"APPLY", "DISCARD", "CANCEL"};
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
