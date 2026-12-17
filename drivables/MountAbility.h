#pragma once
#include "Config.h"
#include "MountNoun.h"

//what a living mount can do, read from its profile. offering an action and running it ask the same question here
namespace Drivables::MountAbility {
	//clips authored on the horse skeleton
	inline bool HorseBody(const Config& c) { return c.livingMount && c.horseAppearance; }

	inline bool Care(const Config& c) { return HorseBody(c); }

	inline bool Kick(const Config& c) { return HorseBody(c); }

	//the profile's own horn clip takes the horn key over the horse's kicks
	inline bool HornClip(const Config& c) { return c.livingMount && c.mountHornClip[0]; }

	inline bool HornRunClip(const Config& c) { return c.livingMount && c.mountHornRunClip[0] && c.mountHornRunSeconds > 0; }

	inline bool Horn(const Config& c) { return Kick(c) || HornClip(c) || HornRunClip(c); }

	inline bool Rear(const Config& c) { return HorseBody(c); }

	//the footwork clips start at the rider's stride phase
	inline bool Footwork(const Config& c) { return HorseBody(c) && c.mountRiderPhaseCarry; }

	inline bool Tack(const Config& c) { return HorseBody(c); }

	inline bool SaddleGun(const Config& c) { return HorseBody(c); }

	inline bool Bond(const Config& c) { return c.livingMount; }

	inline bool Jump(const Config& c) { return c.livingMount && c.jumpVelocity > 0; }

	inline bool OwnVoice(const Config& c) { return c.livingMount && c.mountOwnVoice; }

	inline const char* Noun(const Config* c) { return c && c->mountNoun[0] ? c->mountNoun : MountNoun::kDefault; }
}
