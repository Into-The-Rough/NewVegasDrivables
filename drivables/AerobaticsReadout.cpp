#include "nvse/GameAPI.h"
#include "AerobaticsReadout.h"
#include "Records.h"
#include "Showtime.h"
#include "Log.h"

#include <cstdio>
#include <cstring>

namespace Drivables::AerobaticsReadout
{
	static AerobaticsJudge::State s_state;
	static DWORD s_lastTick = 0;
	constexpr DWORD kStaleMs = 500;

	void Update(const AerobaticsJudge::Frame& frame)
	{
		//the plane pass is skipped off the plane, so a gap means another flight or none
		DWORD now = GetTickCount();
		if (now - s_lastTick > kStaleMs) AerobaticsJudge::Reset(s_state);
		s_lastTick = now;
		AerobaticsJudge::Result result;
		if (!AerobaticsJudge::Advance(s_state, frame, result)) return;
		char eyebrow[48], title[96], body[128];
		AerobaticsJudge::Describe(result, frame.knots, eyebrow, sizeof(eyebrow), title, sizeof(title), body, sizeof(body));
		using RecordsPolicy::Stat;
		Records::JumpNews news = result.kind == AerobaticsJudge::kRolls ? Records::Stunt(Stat::PlaneRolls, (float)result.count)
			: result.kind == AerobaticsJudge::kLoop ? Records::Stunt(Stat::PlaneLoops, (float)result.count)
			: Records::Stunt(Stat::Inverted, result.seconds);
		Log("stunt: %s | %s | %s | count %u seconds %.1f speed %.1f records %u", eyebrow, title, body,
			result.count, result.seconds, result.speed, news.count);
		if (news.count) {
			char graded[128];
			snprintf(graded, sizeof(graded), "%s, %s", title, body);
			strcpy_s(body, graded);
			snprintf(title, sizeof(title), "%s", news.count > 1 ? "New records" : "New record");
			snprintf(eyebrow, sizeof(eyebrow), "%s", news.labels[0]);
			Showtime::Play(Showtime::Cue::Record);
		}
		else Showtime::Play(Showtime::Cue::StuckIt);
		Showtime::ShowCard(eyebrow, title, body);
	}
}
