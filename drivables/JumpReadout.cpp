#include "nvse/GameAPI.h"
#include "JumpReadout.h"
#include "Records.h"
#include "Showtime.h"
#include "Log.h"

namespace Drivables::JumpReadout
{
	static JumpJudge::State s_state;
	static DWORD s_lastTick = 0, s_lastJudged = 0;
	constexpr DWORD kStaleMs = 500;

	bool Update(const JumpJudge::Frame& frame, bool imperial, JumpJudge::Result& result)
	{
		//the player pass is skipped while on foot, so a gap means a different ride or none
		DWORD now = GetTickCount();
		if (now - s_lastTick > kStaleMs) s_state = JumpJudge::State();
		s_lastTick = now;
		if (frame.riding) s_lastJudged = now;
		if (!JumpJudge::Advance(s_state, frame, result)) return false;
		char eyebrow[48], title[96], body[128];
		JumpJudge::Describe(result, imperial, eyebrow, sizeof(eyebrow), title, sizeof(title), body, sizeof(body));
		Records::JumpNews news = Records::Jump(result, result.slowmo);
		Log("jump: %s | %s | %s | air %.2f dist %.1f drop %.1f height %.1f takeoff %.1f impact %.1f up %.2f bounce %u scrape %u turns p/r/y %.0f/%.0f/%.0f deg slowmo %u records %u",
			eyebrow, title, body, result.airtime, result.distance, result.drop, result.height,
			result.takeoffSpeed, result.impactSpeed, result.landingUp,
			result.bounced ? 1u : 0u, result.scraped ? 1u : 0u,
			result.pitch * 57.2958f, result.roll * 57.2958f, result.yaw * 57.2958f, result.slowmo ? 1u : 0u, news.count);
		if (!result.slowmo) return true;
		if (news.count) {
			char graded[128];
			snprintf(graded, sizeof(graded), "%s, %s", eyebrow, body);
			strcpy_s(body, graded);
			if (news.count > 1) snprintf(eyebrow, sizeof(eyebrow), "New records: %s +%u", news.labels[0], news.count - 1);
			else snprintf(eyebrow, sizeof(eyebrow), "New record: %s", news.labels[0]);
			Showtime::Play(Showtime::Cue::Record);
		}
		Showtime::ShowCard(eyebrow, title, body);
		return true;
	}

	bool Active()
	{
		return GetTickCount() - s_lastJudged <= kStaleMs;
	}

	void Clear()
	{
		s_state = JumpJudge::State();
	}
}
