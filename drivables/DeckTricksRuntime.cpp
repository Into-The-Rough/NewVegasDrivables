#include "nvse/GameAPI.h"
#include "DeckTricksRuntime.h"
#include "DeckRideRuntime.h"
#include "DeckGrindRuntime.h"
#include "Records.h"
#include "Showtime.h"
#include "StuntXP.h"
#include "Log.h"
#include "Hints.h"
#include "../dynamics/DeckTricks.h"

#include <cstdio>
#include <cstring>

namespace Drivables::DeckTricksRuntime {
	static DeckTricks::State s_state;
	static bool s_banners = false;

	static void Announce(const char* line, const char* detail, Showtime::Tone tone, const char* note)
	{
		if (s_banners) Showtime::Banner(line, detail, tone, note);
	}

	static void Payout(const DeckTricks::Line& line, const char* names)
	{
		if (line.tricks < DeckTricks::kComboMinTricks) {
			Log("deck trick: banked %.0f | %u trick x%.1f | %s", line.score, line.tricks, line.multiplier, names);
			return;
		}
		Hints::Used("deck.combo");
		StuntXP::Open();
		Records::JumpNews news = Records::Stunt(RecordsPolicy::Stat::BestCombo, line.score);
		char eyebrow[48], title[96], body[128];
		snprintf(eyebrow, sizeof(eyebrow), "%u trick combo", line.tricks);
		snprintf(title, sizeof(title), "%.0f points", line.score);
		snprintf(body, sizeof(body), "%s, x%.1f", names, line.multiplier);
		Log("deck trick: banked %.0f | %u tricks x%.1f | %s | records %u", line.score, line.tricks, line.multiplier, names, news.count);
		if (news.count) {
			char graded[128];
			snprintf(graded, sizeof(graded), "%s, %s", title, body);
			strcpy_s(body, graded);
			snprintf(title, sizeof(title), "%s", news.count > 1 ? "New records" : "New record");
			snprintf(eyebrow, sizeof(eyebrow), "%s", news.labels[0]);
			Showtime::Play(Showtime::Cue::Record);
		} else Showtime::Play(Showtime::Cue::StuckIt);
		Showtime::ShowCard(eyebrow, title, body);
		StuntXP::Close();
	}

	static void Present(const DeckTricks::Report& report, const char* cause = nullptr)
	{
		using DeckTricks::Kind;
		for (unsigned i = 0; i < report.count; i++) {
			const DeckTricks::Line& line = report.lines[i];
			const char* name = DeckTricks::TrickName(line.trick);
			char running[32] = {}, text[64], detail[48], names[128];
			if (line.tricks > 1) snprintf(running, sizeof(running), "Combo %u x%.1f", line.tricks, line.multiplier);
			switch (line.kind) {
				case Kind::Trick:
					if (line.trick == DeckTricks::kManual || line.trick == DeckTricks::kBigAir || DeckTricks::IsGrind(line.trick))
						snprintf(text, sizeof(text), "%s %.1f s", name, line.seconds);
					else snprintf(text, sizeof(text), "%s", name);
					if (line.trick == DeckTricks::kBigAir) snprintf(detail, sizeof(detail), "+%.0f, %s", line.points, JumpJudge::GradeName(line.grade));
					else snprintf(detail, sizeof(detail), "+%.0f", line.points);
					Announce(text, detail, Showtime::Tone::Neutral, running);
					Log("deck trick: %s %s | combo %u x%.1f | running %.0f", text, detail, line.tricks, line.multiplier, line.score);
					break;
				case Kind::Landing:
					snprintf(detail, sizeof(detail), "%s +%.0f", name, line.points);
					Announce(JumpJudge::GradeName(line.grade), detail,
						line.grade <= JumpJudge::kClean ? Showtime::Tone::Good : Showtime::Tone::Neutral, running);
					Log("deck trick: %s landed, %s +%.0f | combo %u x%.1f | running %.0f", name, JumpJudge::GradeName(line.grade),
						line.points, line.tricks, line.multiplier, line.score);
					break;
				case Kind::Banked:
					DeckTricks::Names(line.combo, names, sizeof(names));
					Payout(line, names);
					break;
				case Kind::Lost:
					DeckTricks::Names(line.combo, names, sizeof(names));
					Log("deck trick: lost %.0f | %u tricks x%.1f | %s | %s%s%s", line.score, line.tricks, line.multiplier, names,
						DeckTricks::ReasonName(line.reason), cause ? ", " : "", cause ? cause : "");
					if (line.reason == DeckTricks::Reason::RideOver) break;
					snprintf(detail, sizeof(detail), "%.0f points %s", line.score, DeckTricks::ReasonName(line.reason));
					Announce(line.tricks >= DeckTricks::kComboMinTricks ? "Combo lost" : "Trick lost", detail, Showtime::Tone::Bad, "");
					break;
			}
		}
	}

	void Frame(float dt, bool grounded, bool manual, bool bailing)
	{
		//the bail site loses the combo this frame
		if (bailing) return;
		Present(manual ? DeckTricks::ManualTick(s_state, dt) : DeckTricks::ManualEnded(s_state));
		UInt8 grind = DeckGrindRuntime::Trick();
		Present(DeckTricks::IsGrind(grind) ? DeckTricks::GrindTick(s_state, dt, grind) : DeckTricks::GrindEnded(s_state));
		Present(DeckTricks::Step(s_state, dt, grounded));
	}

	void Popped(float scale, bool flip, float flight)
	{
		Present(DeckTricks::Pop(s_state, scale, flip, flight));
	}

	void Landed(float upDot, float fall)
	{
		DeckRideRuntime::Landing landing = DeckRideRuntime::JudgeLanding(upDot, fall);
		Present(DeckTricks::Landed(s_state, DeckTricks::LandingGrade(landing == DeckRideRuntime::Landing::Bad, landing == DeckRideRuntime::Landing::Sketchy, upDot)));
	}

	void Spun(unsigned halves) { Present(DeckTricks::Spun(s_state, halves)); }

	void Grab(float dt, bool held) { Present(held ? DeckTricks::GrabTick(s_state, dt) : DeckTricks::GrabEnded(s_state)); }

	void Judged(const JumpJudge::Result& verdict)
	{
		Present(DeckTricks::BigAir(s_state, verdict.airtime, verdict.distance, verdict.grade));
	}

	void Bailed(const char* cause)
	{
		Present(DeckTricks::Bailed(s_state, DeckTricks::Reason::Bail), cause);
	}

	void Configure(bool banners) { s_banners = banners; }

	void Reset()
	{
		Present(DeckTricks::Reset(s_state));
	}
}
