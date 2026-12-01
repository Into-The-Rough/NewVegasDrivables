#pragma once
#include "SessionLimits.h"

namespace HorseHoofTrace
{
	//the player's ride and every ai session
	constexpr unsigned kSlots = Drivables::kMaxAiSessions + 1;
	enum Outcome { kNone, kInvalidActor, kMissingSlot, kMissingSound, kNoNode, kOutOfRange,
		kUnresolved, kRejected, kQueued, kOutcomeCount };
	struct Playback
	{
		Outcome outcome = kNone;
		unsigned form = 0;
		unsigned key = ~0u;
		float nodeOffset = 0;
	};

	void InitHooks();
	void Reset(unsigned actorID);
	void Frame(unsigned slot, unsigned actorID, unsigned group, float frequency,
		bool grounded, bool blocked, unsigned contacts, const Playback& playback, float dt);
}
