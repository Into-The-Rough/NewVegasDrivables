#pragma once
#include "HordeElementPolicy.h"

namespace Drivables::Horde
{
	void Update(float dt);
	bool Active();
	bool StartChallenge();
	void StopChallenge();
	void ChallengeScore(unsigned& kills, unsigned& wave, unsigned& alive);
	void Wipeout();
	void Element(HordeElementPolicy::Kind kind);
	void Reset();
}
