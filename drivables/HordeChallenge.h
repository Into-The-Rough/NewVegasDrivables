#pragma once
#include "HordeChallengePolicy.h"

namespace Drivables::HordeChallenge
{
	using Phase = HordeChallengePolicy::Phase;
	using Result = HordeRecords::Result;
	enum class Action { None, Start, Retire, Home };
	struct Status {
		Phase phase = Phase::Idle;
		float remaining = HordeChallengePolicy::kDuration, countdown = HordeChallengePolicy::kCountdown;
		unsigned kills = 0, wave = 1, alive = 0;
		Result result = Result::None;
		HordeRecords::Board records;
		bool newBest = false, saved = true;
		bool available = false, here = false, travelling = false, canReturn = false;
	};
	bool Active();
	bool Results();
	bool InArena();
	Status Current();
	void Queue(Action action);
	bool ProcessPending();
	void Update(float dt);
	void Reset();
}
