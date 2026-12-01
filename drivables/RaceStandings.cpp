#include <windows.h>
#include "nvse/GameAPI.h"
#include "RaceStandings.h"
#include "MenuDraw.h"
#include "NativeUI.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Drivables::RaceStandings
{
	using namespace MenuDraw;

	//hud virtual space, 960 tall
	constexpr float kX = 22, kTop = 150, kWidth = 330, kHeader = 40, kRow = 34;
	constexpr float kSlide = 9.0f, kFadeIn = 4.0f, kMarkSeconds = 2.5f;
	//the road shows through the list, panel and text alike
	constexpr float kOpacity = 0.6f;

	struct Slot { float y = 0, mark = 0; unsigned place = 0; int moved = 0; bool seen = false; };
	static Slot s_slots[RaceCore::kRacers];
	static float s_alpha = 0;
	static LARGE_INTEGER s_clock, s_frequency;
	static bool s_wasShown = false;

	static float RealStep()
	{
		LARGE_INTEGER now;
		QueryPerformanceCounter(&now);
		if (!s_frequency.QuadPart) QueryPerformanceFrequency(&s_frequency);
		float step = s_clock.QuadPart ? (float)(now.QuadPart - s_clock.QuadPart) / (float)s_frequency.QuadPart : 0;
		s_clock = now;
		return step > 0 && step < 0.1f ? step : 0;
	}

	bool Collect(View& view)
	{
		view.count = Racing::LiveStandings(view.rows, RaceCore::kRacers);
		Racing::LiveStatus status;
		if (Racing::GetLiveStatus(status)) { view.lap = status.lap; view.laps = status.laps; }
		if (!view.count && s_wasShown) {
			for (Slot& slot : s_slots) slot = Slot();
			s_alpha = 0;
		}
		s_wasShown = view.count != 0;
		return view.count != 0;
	}

	static void Arrow(ImDrawList* draw, const Canvas& canvas, float x, float y, int moved, float alpha)
	{
		ImU32 color = NativeUI::Hud(alpha);
		float h = moved > 0 ? -7.0f : 7.0f;
		draw->AddTriangleFilled(canvas.Point(x - 6, y - h * 0.5f), canvas.Point(x + 6, y - h * 0.5f), canvas.Point(x, y + h * 0.5f), color);
	}

	void Draw(ImDrawList* draw, const ImVec2& display, const View& view, bool pad)
	{
		if (!view.count) return;
		float dt = RealStep();
		Canvas canvas;
		canvas.scale = display.y / 960.0f;
		s_alpha = (std::min)(1.0f, s_alpha + dt * kFadeIn);
		NativeUI::BeginFrame(s_alpha * kOpacity, NativeUI::Pointer(), pad);
		NativeUI::SetLive(false);
		float height = kHeader + kRow * view.count + 10;
		NativeUI::Panel(draw, canvas, kX, kTop, kWidth, height);
		char header[32];
		if (view.laps) sprintf_s(header, "LAP %u / %u", view.lap, view.laps);
		else strcpy_s(header, "STANDINGS");
		NativeUI::Text(draw, canvas, GameFonts::kGlowLarge, kX + 16, kTop + 8, 24, NativeUI::Hud(1), header);
		NativeUI::Rule(draw, canvas, kX + 10, kTop + kHeader - 2, kWidth - 20, 0.45f);
		float ease = 1 - std::exp(-dt * kSlide);
		for (unsigned i = 0; i < view.count; i++) {
			const Racing::StandingRow& row = view.rows[i];
			if (row.racer >= RaceCore::kRacers) continue;
			Slot& slot = s_slots[row.racer];
			float target = (float)i;
			if (!slot.seen) { slot.seen = true; slot.y = target; slot.place = i; }
			if (slot.place != i) {
				slot.moved = i < slot.place ? 1 : -1;
				slot.mark = kMarkSeconds;
				slot.place = i;
			}
			slot.y += (target - slot.y) * ease;
			slot.mark = (std::max)(0.0f, slot.mark - dt);
			float y = kTop + kHeader + 4 + slot.y * kRow;
			if (row.player) NativeUI::Highlight(draw, canvas, kX + 6, y, kWidth - 12, kRow - 2);
			char place[8], gap[24];
			sprintf_s(place, "%u", i + 1);
			if (row.dnf) strcpy_s(gap, "DNF");
			else if (row.finished) strcpy_s(gap, "FINISHED");
			else if (row.lapsDown) sprintf_s(gap, "+%u LAP%s", row.lapsDown, row.lapsDown > 1 ? "S" : "");
			else if (row.gapMetres >= 1) sprintf_s(gap, "+%.0f m", row.gapMetres);
			else gap[0] = 0;
			float fade = row.dnf ? 0.45f : 1.0f;
			NativeUI::Text(draw, canvas, GameFonts::kGlowLarge, kX + 36, y + 4, 22, NativeUI::Hud(fade), place, NativeUI::Align::Right);
			if (slot.mark > 0) Arrow(draw, canvas, kX + 50, y + kRow * 0.5f - 1, slot.moved, (std::min)(1.0f, slot.mark) * fade);
			NativeUI::TextFit(draw, canvas, GameFonts::kLarge, kX + 62, y + 6, 20, 150, NativeUI::Hud(row.player ? fade : 0.85f * fade), row.name);
			NativeUI::Text(draw, canvas, GameFonts::kLarge, kX + kWidth - 16, y + 8, 18, NativeUI::Hud(0.7f * fade), gap, NativeUI::Align::Right);
		}
	}
}
