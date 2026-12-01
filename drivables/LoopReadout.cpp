#include "nvse/GameAPI.h"
#include "LoopReadout.h"
#include "Showtime.h"
#include "Records.h"
#include "StuntXP.h"
#include "Log.h"

namespace Drivables::LoopReadout
{
	static LoopJudge::State s_state;
	static DWORD s_lastTick = 0;
	constexpr DWORD kStaleMs = 500;

	void Update(const LoopJudge::Frame& frame, bool imperial)
	{
		//the player pass is skipped while on foot, so a gap means a different ride or none
		DWORD now = GetTickCount();
		if (now - s_lastTick > kStaleMs) LoopJudge::Reset(s_state);
		s_lastTick = now;
		LoopJudge::Result result;
		if (!LoopJudge::Advance(s_state, frame, result)) return;
		char eyebrow[48], title[96], body[128];
		LoopJudge::Describe(result, imperial, eyebrow, sizeof(eyebrow), title, sizeof(title), body, sizeof(body));
		Log("loop: %s | %s | %s | height %.1f pitch %.0f deg entry %.1f top %.1f gap %.2f scrape %u",
			eyebrow, title, body, result.height, result.pitch * 57.2958f, result.entrySpeed, result.topSpeed,
			result.longestGap, result.scraped ? 1u : 0u);
		Showtime::Play(Showtime::Cue::StuckIt);
		Showtime::ShowCard(eyebrow, title, body);
		unsigned band = StuntXPPolicy::Band(StuntXPPolicy::kLoop, result.height, false);
		if (band) {
			StuntXP::Open(StuntXPPolicy::LoopGrade(result.grade));
			StuntXP::Feat(StuntXPPolicy::Key(StuntXPPolicy::kLoopKey, (UInt32)Records::CurrentRide(), band),
				StuntXPPolicy::kLadder[band - 1]);
			StuntXP::Close();
		}
	}
}
