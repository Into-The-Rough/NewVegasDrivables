#pragma once

#include "Hints.h"
#include "Showtime.h"
#include "HorseAffinityFeedback.h"
#include "AwardNotification.h"
#include "SightView.h"
#include "RaceStandings.h"
#include "HordeChallenge.h"

struct ImDrawList;
struct ImVec2;

namespace Drivables::Overlays
{
	//gameplay cards drawn over the hud while the f10 menu is shut
	struct Frame
	{
		Hints::Card hint;
		Hints::Card alerts[2];
		unsigned alertCount = 0;
		Showtime::Card show;
		Showtime::Big big;
		Showtime::BannerView banner;
		HorseAffinityFeedback::Card affinity;
		bool affinityShown = false;
		AwardNotification::Card award;
		bool awardShown = false;
		bool hintShown = false, showShown = false, bigShown = false, bannerShown = false;
		bool sightShown = false;
		RaceStandings::View standings;
		bool standingsShown = false;
		HordeChallenge::Status horde;
		bool hordeShown = false;
		bool balloonShown = false, gliderShown = false, seatShown = false, trafficShown = false, trainShown = false;

		bool Cards() const { return hintShown || alertCount || showShown || bigShown || bannerShown || affinityShown || awardShown; }
		bool Any() const { return Cards() || sightShown || standingsShown || hordeShown || balloonShown || gliderShown || seatShown || trafficShown || trainShown; }
	};

	Frame Collect();
	void Draw(ImDrawList* draw, const ImVec2& display, const Frame& frame, bool pad);
}
