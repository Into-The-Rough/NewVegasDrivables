#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "RacePresentation.h"
#include "RaceAudio.h"
#include "RideControls.h"
#include "Hints.h"
#include "Showtime.h"
#include "RaceLapRecords.h"
#include "RaceAnnouncer.h"
#include "Log.h"

#include <cmath>
#include <cstdio>

namespace Drivables::RacePresentation
{
	constexpr float kUnseenSeconds = 0.5f;

	static float s_flybyTime = -1;
	static bool s_flybySeen = false, s_skipHeld = true;
	static RaceFlyby::Shot s_shot;
	static unsigned s_countShown = 0, s_splitLaps = 0, s_bestLapNumber = 0, s_ride = 0;
	//s_heldRecord is the stored lap record when the race started, zero for a first race
	static float s_lapStart = 0, s_bestLap = 0, s_heldRecord = 0;
	static char s_course[128] = {};

	static bool SkipHeld() { return RideControls::ControlHeld(RideControls::kActivate); }

	void Reset()
	{
		s_flybyTime = -1;
		s_shot = RaceFlyby::Shot();
		s_countShown = s_splitLaps = s_bestLapNumber = s_ride = 0;
		s_lapStart = s_bestLap = s_heldRecord = 0;
		*s_course = 0;
	}

	bool StartFlyby(bool enabled, const char* course, unsigned laps, unsigned entrants)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!enabled || !pc || !pc->IsThirdPerson()) return false;
		s_flybyTime = 0;
		s_flybySeen = false;
		s_skipHeld = SkipHeld();
		char detail[48];
		snprintf(detail, sizeof(detail), "%u %s, %u %s", laps, laps == 1 ? "lap" : "laps", entrants, entrants == 1 ? "racer" : "racers");
		bool pad = RideControls::PadUsedLast();
		char key[48], note[64];
		Hints::KeyLabel(RideControls::Action::Exit, key, pad);
		snprintf(note, sizeof(note), pad ? "(%s) TO SKIP" : "%s TO SKIP", key);
		Showtime::Banner(course, detail, Showtime::Tone::Neutral, note);
		Log("race: grid fly-by");
		return true;
	}

	bool FlybyRunning() { return s_flybyTime >= 0; }

	bool StepFlyby(float dt, const RaceFlyby::Vec* grid, unsigned count, float heading)
	{
		if (s_flybyTime < 0) return false;
		s_flybyTime += dt;
		bool held = SkipHeld();
		bool skip = held && !s_skipHeld;
		s_skipHeld = held;
		if (skip || s_flybyTime >= RaceFlyby::kSeconds || (s_flybyTime > kUnseenSeconds && !s_flybySeen) || !count) {
			Log("race: fly-by %s at %.2fs", skip ? "skipped" : s_flybySeen ? "finished" : "not shown", s_flybyTime);
			s_flybyTime = -1;
			s_shot = RaceFlyby::Shot();
			return false;
		}
		RaceFlyby::Vec forward = { std::sin(heading), std::cos(heading), 0 };
		float across = 0;
		for (unsigned i = 1; i < count; i++)
			across += (grid[i].x - grid[0].x) * forward.y - (grid[i].y - grid[0].y) * forward.x;
		s_shot = RaceFlyby::Evaluate(grid, count, 0, forward, across > 0 ? -1.0f : 1.0f, s_flybyTime);
		return true;
	}

	bool FlybyView(NiVector3& position, NiVector3& target, float& weight)
	{
		if (s_flybyTime < 0 || s_shot.done) return false;
		position = { s_shot.position.x, s_shot.position.y, s_shot.position.z };
		target = { s_shot.target.x, s_shot.target.y, s_shot.target.z };
		weight = s_shot.weight;
		s_flybySeen = true;
		return true;
	}

	void Countdown(unsigned number)
	{
		if (!number || (s_countShown && number >= s_countShown)) return;
		s_countShown = number;
		Showtime::Countdown(number, !RaceAudio::CountdownSounds());
	}

	void Go(const char* course, unsigned ride)
	{
		s_countShown = s_splitLaps = s_bestLapNumber = 0;
		s_lapStart = s_bestLap = 0;
		strncpy_s(s_course, course ? course : "", _TRUNCATE);
		s_ride = ride;
		s_heldRecord = RaceLapRecords::Best(s_course, s_ride);
		Showtime::Countdown(0, false);
	}

	void Laps(unsigned lapsDone, unsigned laps, float time, bool finished)
	{
		if (lapsDone <= s_splitLaps) return;
		s_splitLaps = lapsDone;
		float lapTime = time - s_lapStart, raceBest = s_bestLap, held = RaceLapRecords::Best(s_course, s_ride);
		s_lapStart = time;
		bool stored = RaceLapRecords::Submit(s_course, s_ride, lapTime);
		//a lap record beats a time from an earlier race, a first race only sets one
		bool record = stored && s_heldRecord > 0, first = stored && held <= 0;
		bool best = raceBest > 0 && lapTime < raceBest;
		if (raceBest <= 0 || best) {
			s_bestLap = lapTime;
			s_bestLapNumber = lapsDone;
		}
		char lap[16], old[16], gap[16] = {}, line[64], detail[48], note[32] = {};
		RaceLapRecords::FormatLap(lap, sizeof lap, lapTime);
		RaceLapRecords::FormatLap(old, sizeof old, held);
		Showtime::Tone tone = Showtime::Tone::Neutral;
		if (raceBest > 0) {
			snprintf(gap, sizeof gap, "%+.1f s", lapTime - raceBest);
			tone = best ? Showtime::Tone::Good : Showtime::Tone::Bad;
		}
		if (record) {
			RaceAnnouncer::Moment(RaceAnnouncerCore::Moment::Record, 0);
			tone = Showtime::Tone::Good;
			Showtime::Play(Showtime::Cue::Record);
			snprintf(note, sizeof note, "LAP RECORD, WAS %s", old);
			Log("race: lap record %.2f on %s ride %u, was %.2f", lapTime, s_course, s_ride, held);
		} else if (first) strcpy_s(note, "RECORD SET");
		else if (best) strcpy_s(note, "BEST LAP");
		if (laps > 1 && lapsDone + 1 == laps) {
			RaceAudio::FinalLap();
			snprintf(detail, sizeof detail, "LAP %u   %s%s%s", lapsDone, lap, *gap ? "   " : "", gap);
			Showtime::Banner("FINAL LAP", detail, tone, note);
		} else if (record) {
			snprintf(line, sizeof line, "LAP RECORD   %s", lap);
			snprintf(detail, sizeof detail, "Old record %s", old);
			snprintf(note, sizeof note, "LAP %u", lapsDone);
			Showtime::Banner(line, detail, tone, note);
		} else if (!finished) {
			snprintf(line, sizeof line, "LAP %u   %s", lapsDone, lap);
			Showtime::Banner(line, gap, tone, note);
		}
	}

	void BestLap(char* out, unsigned size)
	{
		if (!out || !size) return;
		*out = 0;
		if (s_bestLap <= 0) return;
		char lap[16];
		RaceLapRecords::FormatLap(lap, sizeof lap, s_bestLap);
		bool held = RaceLapRecords::Best(s_course, s_ride) == s_bestLap;
		const char* mark = "";
		if (held && s_heldRecord <= 0) mark = "  RECORD SET";
		else if (held && s_bestLap < s_heldRecord) mark = "  LAP RECORD";
		snprintf(out, size, "BEST LAP %s (LAP %u)%s", lap, s_bestLapNumber, mark);
	}
}
