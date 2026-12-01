#include "nvse/GameAPI.h"
#include "RaceCardPage.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables::RaceCardPage
{
	using namespace NativeUI;

	constexpr float kLeft = 100, kRight = 1500, kSubTabY = 148, kRuleY = 198, kPromptY = 796;
	constexpr float kFigureY = 300, kFigureW = 440;

	static void Figure(ImDrawList* draw, const Canvas& canvas, float x, const char* label, const char* value)
	{
		Text(draw, canvas, GameFonts::kLarge, x, kFigureY, 21, Hud(0.55f), label);
		TextFit(draw, canvas, GameFonts::kGlowFutura, x, kFigureY + 34, 84, kFigureW, Hud(1), value);
	}

	Action Draw(ImDrawList* draw, const Canvas& canvas, const Racing::LiveStatus& status, bool canReturn)
	{
		Text(draw, canvas, GameFonts::kLarge, kLeft + 16, kSubTabY, 21, Hud(0.55f), "RACE IN PROGRESS");
		Rule(draw, canvas, kLeft, kRuleY, kRight - kLeft);
		char course[96];
		strncpy_s(course, status.course ? status.course : "", _TRUNCATE);
		for (char* c = course; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
		TextFit(draw, canvas, GameFonts::kGlowLarge, kLeft + 16, 222, 30, kRight - kLeft - 32, Hud(1), course);
		char place[32], lap[32], time[32];
		sprintf_s(place, "%u / %u", status.place, status.entrants);
		sprintf_s(lap, "%u / %u", status.lap, status.laps);
		float seconds = std::isfinite(status.time) && status.time > 0 ? status.time : 0;
		sprintf_s(time, "%02d:%05.2f", (int)seconds / 60, std::fmod(seconds, 60.0f));
		Figure(draw, canvas, kLeft + 16, status.finished ? "FINISHED" : status.dnf ? "DID NOT FINISH" : "POSITION", place);
		Figure(draw, canvas, kLeft + 16 + kFigureW + 30, "LAP", lap);
		Figure(draw, canvas, kLeft + 16 + 2 * (kFigureW + 30), "TIME", time);
		Rule(draw, canvas, kLeft, 470, kRight - kLeft, 0.3f);
		TextWrapped(draw, canvas, GameFonts::kLarge, kLeft + 16, 494, 21, 30, 900, Hud(0.75f),
			"Restart lines the same field up on the grid again. Retire ends the race here. "
			"Return home ends it and takes you back where you came from.");
		Prompt prompts[4] = {
			{ "x", "R", "RESTART" },
			{ "y", "T", "RETIRE" },
			{ "lb", "H", "RETURN HOME", canReturn },
			{ "b", "ESC", "RESUME" },
		};
		switch (Prompts(draw, canvas, 1496, kPromptY, prompts, 4)) {
		case 0: return Action::Restart;
		case 1: return Action::Retire;
		case 2: return Action::Home;
		case 3: return Action::Resume;
		}
		return Action::None;
	}
}
