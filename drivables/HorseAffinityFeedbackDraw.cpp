#include "nvse/GameAPI.h"
#include "HorseAffinityFeedback.h"
#include "NativeUI.h"
#include <algorithm>
#include <cmath>

namespace Drivables::HorseAffinityFeedback
{
	void Draw(ImDrawList* draw, const ImVec2& display, const Card& card, bool pad, float right, float bottom)
	{
		using namespace MenuDraw;
		Canvas canvas;
		canvas.scale = display.y / 960.f;
		float width = card.milestone ? 660.f : 430.f;
		width = (std::min)(width, display.x / canvas.scale - 32.f);
		float height = card.milestone ? 162.f : 112.f;
		float x = card.milestone ? (display.x / canvas.scale - width) * .5f : right / canvas.scale - width;
		float y = card.milestone ? 134.f : bottom / canvas.scale - height;
		float alpha = Clamp(card.alpha, 0, 1);
		if (!card.reducedMotion) {
			if (card.milestone) y -= (1 - alpha) * 7;
			else x += (1 - alpha) * 12;
		}
		NativeUI::BeginFrame(alpha, NativeUI::Pointer(), pad);
		NativeUI::SetLive(false);
		ImU32 dark = Color(15, 20, 16, (UInt8)(210 * alpha)), clear = Color(15, 20, 16, 0);
		float edge = card.milestone ? 56.f : 32.f;
		if (card.milestone)
			draw->AddRectFilledMultiColor(canvas.Point(x, y), canvas.Point(x + edge, y + height), clear, dark, dark, clear);
		Filled(draw, canvas.Box(x + (card.milestone ? edge : 0), y, width - edge * (card.milestone ? 2 : 1), height), dark);
		draw->AddRectFilledMultiColor(canvas.Point(x + width - edge, y), canvas.Point(x + width, y + height), dark, clear, clear, dark);
		if (card.milestone) {
			NativeUI::Rule(draw, canvas, x, y, width, .8f);
			NativeUI::Rule(draw, canvas, x, y + height, width, .8f);
		}
		else NativeUI::RuleVertical(draw, canvas, x, y, height, .85f);
		float icon = card.milestone ? 94.f : 62.f;
		float pulse = card.reducedMotion ? 0.f : 3.f * sinf(3.14159265f * Clamp(card.age / .48f, 0, 1));
		NativeUI::Image(draw, canvas.Box(x + 18 - pulse * .5f, y + (height - icon - pulse) * .5f, icon + pulse, icon + pulse),
			"interface\\drivables\\horsewheel\\pet_on.dds", NativeUI::Hud());
		float markX = x + icon + 5, markY = y + (height + icon) * .5f - 12;
		Filled(draw, canvas.Box(markX, markY, 22, 22), Color(15, 20, 16, (UInt8)(240 * alpha)));
		Outline(draw, canvas.Box(markX, markY, 22, 22), NativeUI::Hud(.8f));
		if (card.milestone) {
			ImVec2 points[10];
			for (unsigned i = 0; i < 10; ++i) {
				float angle = -1.57079633f + i * .62831853f, radius = i % 2 ? 3.5f : 8.f;
				points[i] = canvas.Point(markX + 11 + cosf(angle) * radius, markY + 11 + sinf(angle) * radius);
			}
			draw->AddPolyline(points, 10, NativeUI::Hud(), ImDrawFlags_Closed, 1.5f * canvas.scale);
		}
		else {
			draw->AddLine(canvas.Point(markX + 5, markY + 11), canvas.Point(markX + 17, markY + 11), NativeUI::Hud(), 2 * canvas.scale);
			draw->AddLine(canvas.Point(markX + 11, markY + 5), canvas.Point(markX + 11, markY + 17), NativeUI::Hud(), 2 * canvas.scale);
		}
		float textX = x + icon + 36, textWidth = width - icon - 54;
		if (card.milestone) {
			NativeUI::Text(draw, canvas, GameFonts::kLarge, textX, y + 20, 18, NativeUI::Hud(.8f), "BOND STRENGTHENED");
			NativeUI::Text(draw, canvas, GameFonts::kGlowFutura, textX, y + 48, 46, NativeUI::Hud(), card.title);
			NativeUI::TextFit(draw, canvas, GameFonts::kLarge, textX, y + 110, 22, textWidth, NativeUI::Hud(.9f), card.detail);
		}
		else {
			NativeUI::TextFit(draw, canvas, GameFonts::kLarge, textX, y + 12, 16, textWidth, NativeUI::Hud(.75f), card.name);
			NativeUI::TextFit(draw, canvas, GameFonts::kGlowLarge, textX, y + 35, 28, textWidth, NativeUI::Hud(), card.title);
			NativeUI::TextFit(draw, canvas, GameFonts::kLarge, textX, y + 70, 18, textWidth, NativeUI::Hud(.85f), card.detail);
			float t = card.reducedMotion ? 1.f : Clamp((card.age - .16f) / .6f, 0, 1);
			t = t * t * (3 - 2 * t);
			float progress = card.before + (card.after - card.before) * t;
			Filled(draw, canvas.Box(textX, y + 98, textWidth, 3), NativeUI::Hud(.2f));
			Filled(draw, canvas.Box(textX, y + 98, textWidth * progress, 3), NativeUI::Hud());
		}
	}
}
