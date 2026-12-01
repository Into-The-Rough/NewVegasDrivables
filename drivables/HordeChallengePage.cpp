#include "nvse/GameAPI.h"
#include "HordeChallengePage.h"
#include <cmath>
#include <cstdio>

namespace Drivables::HordeChallengePage
{
	using namespace NativeUI;
	using HordeChallenge::Phase;
	using HordeChallenge::Action;
	using HordeChallenge::Result;

	static const char* Outcome(Result result)
	{
		switch (result) {
		case Result::Survived: return "SURVIVED";
		case Result::Wrecked: return "BUGGY DESTROYED";
		case Result::Died: return "YOU DIED";
		case Result::Abandoned: return "LEFT THE BUGGY";
		case Result::Retired: return "RETIRED";
		default: return "COULD NOT START";
		}
	}

	static const char* Label(const HordeChallenge::Status& status)
	{
		if (status.result != Result::None) return Outcome(status.result);
		switch (status.phase) {
		case Phase::Travelling: return "TRAVELLING TO THE DRIVE-IN";
		case Phase::Preparing: return "BOARDING YOUR APOCALYPTIC BUGGY";
		case Phase::Countdown: return "GET READY";
		case Phase::Running: return "SURVIVE THE HORDE";
		case Phase::Survived: return "SURVIVED";
		case Phase::Failed: return "CHALLENGE FAILED";
		case Phase::Retired: return "RETIRED";
		default: return "SURVIVAL CHALLENGE";
		}
	}

	static void Figures(const HordeChallenge::Status& status, char* text, size_t size)
	{
		unsigned seconds = (unsigned)std::ceil(status.remaining);
		if (status.phase == Phase::Countdown) sprintf_s(text, size, "GET READY  %.0f", std::ceil(status.countdown));
		else if (status.phase == Phase::Preparing) sprintf_s(text, size, "BOARDING YOUR BUGGY");
		else if (status.result != Result::None) {
			unsigned elapsed = (unsigned)(HordeChallengePolicy::kDuration - status.remaining);
			sprintf_s(text, size, "%u KILLS    |    %u:%02u SURVIVED    |    WAVE %u", status.kills, elapsed / 60, elapsed % 60, status.wave);
		}
		else if (status.phase == Phase::Idle && status.records.runs) {
			const auto& last = status.records.last;
			sprintf_s(text, size, "LAST RUN: %u KILLS  |  %u:%02u  |  %s", last.kills,
				last.milliseconds / 60000, last.milliseconds / 1000 % 60, Outcome(last.result));
		}
		else sprintf_s(text, size, "%u:%02u LEFT    |    %u KILLS    |    WAVE %u", seconds / 60, seconds % 60, status.kills, status.wave);
	}

	static void Records(ImDrawList* draw, const Canvas& canvas, const HordeChallenge::Status& status)
	{
		const auto& board = status.records;
		char text[160];
		sprintf_s(text, "BEST TIME %u:%02u    |    %u WINS / %u RUNS    |    %llu TOTAL KILLS",
			board.bestTime / 60000, board.bestTime / 1000 % 60, board.wins, board.runs, (unsigned long long)board.totalKills);
		TextFit(draw, canvas, GameFonts::kLarge, 116, 540, 23, 1360, Hud(0.8f), text);
		Text(draw, canvas, GameFonts::kLarge, 116, 582, 22, Hud(0.65f), "HIGH SCORES");
		if (!board.count) Text(draw, canvas, GameFonts::kLarge, 116, 617, 22, Hud(0.6f), "Finish a run to set your first score.");
		for (unsigned i = 0; i < board.count; ++i) {
			const auto& run = board.top[i];
			sprintf_s(text, "%u.   %u KILLS     %u:%02u     WAVE %u     %s", i + 1, run.kills,
				run.milliseconds / 60000, run.milliseconds / 1000 % 60, run.wave, Outcome(run.result));
			TextFit(draw, canvas, GameFonts::kLarge, 116, 617 + i * 28.0f, 22, 1360, Hud(i ? 0.65f : 1.0f), text);
		}
	}

	Action Draw(ImDrawList* draw, const Canvas& canvas, const HordeChallenge::Status& status)
	{
		Text(draw, canvas, GameFonts::kGlowLarge, 116, 230, 38, Hud(1), "MOJAVE DRIVE-IN HORDE");
		Text(draw, canvas, GameFonts::kLarge, 116, 290, 24, Hud(0.65f), Label(status));
		char figures[128]; Figures(status, figures, sizeof figures);
		TextFit(draw, canvas, GameFonts::kGlowLarge, 116, 358, 46, 1360, Hud(1), figures);
		Rule(draw, canvas, 100, 430, 1400, 0.35f);
		TextWrapped(draw, canvas, GameFonts::kLarge, 116, 455, 22, 28, 1360, Hud(0.8f),
			"Survive five minutes. Kills add to your score without awarding XP. Leave or lose the buggy and the run ends. "
			"Go again supplies a repaired, fuelled buggy. Player death uses the normal save reload.");
		if (!status.saved) Text(draw, canvas, GameFonts::kLarge, 116, 512, 21, Hud(0.8f), "This run's records could not be saved.");
		else if (status.newBest) Text(draw, canvas, GameFonts::kGlowLarge, 116, 512, 21, Hud(1), "NEW HIGH SCORE");
		Records(draw, canvas, status);
		bool running = HordeChallengePolicy::Running(status.phase);
		Prompt prompts[] = {
			{ "a", "S", status.here ? "GO AGAIN" : "START HORDE", status.available && !status.travelling },
			{ "y", "T", "RETIRE", running && !status.travelling },
			{ "lb", "H", "GO HOME", status.canReturn },
		};
		switch (Prompts(draw, canvas, 1496, 796, prompts, 3)) {
		case 0: return Action::Start;
		case 1: return Action::Retire;
		case 2: return Action::Home;
		default: return Action::None;
		}
	}

	void DrawHUD(ImDrawList* draw, const ImVec2& display, const HordeChallenge::Status& status)
	{
		Canvas canvas;
		canvas.scale = display.y / 960.0f;
		float centre = display.x / canvas.scale * 0.5f;
		char figures[128]; Figures(status, figures, sizeof figures);
		Frame(draw, canvas, centre - 350, 45, 700, 78, 0.8f);
		Text(draw, canvas, GameFonts::kLarge, centre, 55, 19, Hud(0.65f), "MOJAVE DRIVE-IN HORDE", Align::Centre);
		Text(draw, canvas, GameFonts::kGlowLarge, centre, 84, 25, Hud(1), figures, Align::Centre);
	}
}
