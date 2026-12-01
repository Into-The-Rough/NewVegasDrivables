#pragma once
#include "Config.h"
#include "CompanionMountPolicy.h"

class Actor;
struct NiVector3;

namespace Drivables::CompanionMountCatchup
{
	using State = CompanionMountPolicy::CatchupState;
	bool Update(State& state, const Config& config, UInt32 index, Actor* rider,
		Actor* mount, bool ready, float dt);

	enum class PairMove {
		Refused,
		Moved,
		Lost
	};
	//the current bank's ridden horse onto the point facing the heading and its rider into the saddle over it, moved from
	//a loaded actor. lost when the bank's ride did not survive the move, the pair is stable again once PairReady
	PairMove MovePair(const Config& config, UInt32 index, Actor* mount, UInt32 anchorID, const NiVector3& point,
		float heading);
	bool PairReady(UInt32 index, Actor* mount);
}
