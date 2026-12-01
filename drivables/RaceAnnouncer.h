#pragma once
#include "dynamics/RaceAnnouncerCore.h"

namespace Drivables::RaceAnnouncer {
	void ReloadSettings(const char* path);
	//one frame of the race as Racing.cpp sees it, the announcer adds the sky, the road and the moments
	void Update(RaceAnnouncerCore::Facts& facts, bool playing, float dt);
	//something that happened at an instant, kept until the next frame
	void Moment(RaceAnnouncerCore::Moment kind, unsigned racer);
	void Reset();
}
