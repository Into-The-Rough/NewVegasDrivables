#pragma once
#include <cstdint>

//why a spawn was refused decides when its quest looks again. pure, the director reads the player's place for it

namespace Drivables::EncounterRefusals {
	enum Kind : uint8_t {
		kNone = 0,
		kTransient, //in view, a fight near, no clear ground right now: the quest backs off on its own clock
		kCapacity, //slots full: no clock, eligibility catches it before the spawn
		kPlace, //no road or marker within reach, outside the world: held until the player moves on or changes worldspace
		kSession //a pool missing, switched off: held until the world resets
	};

	struct Refusal {
		Kind kind = kNone;
		const char* why = nullptr;
	};

	//a quest's first transient refusal waits this long, each next one twice the last up to the cap
	constexpr float kBackOffFirst = 10.0f;
	constexpr float kBackOffCap = 60.0f;
	//a place refusal holds until the player has moved this far from where it was refused
	constexpr float kPlaceMove = 1500.0f;

	struct Where {
		float x = 0, y = 0;
		uint32_t world = 0;
	};

	struct Hold {
		Kind kind = kNone;
		float wait = 0; //seconds left of a transient back-off
		float backOff = 0; //the last transient wait, 0 after a success
		Where at; //where a place refusal was made
		char why[128] = {}; //a copy, refusal texts often live in a buffer the next refusal rewrites
	};

	const char* KindName(Kind kind);
	//a refusal holds its quest by its kind, capacity leaves it to eligibility
	void Note(Hold& hold, const Refusal& refusal, const Where& where);
	//a spawn that rode clears the hold and its back-off
	void Succeeded(Hold& hold);
	void Tick(Hold& hold, float dt);
	//the quest waits on its last refusal, why names it
	bool Held(Hold& hold, const Where& where, const char** why);
	//seconds to the director's next attempt: the interval, a cooldown ending sooner when nothing was eligible, or the
	//rolled pick's own back-off when it was refused for now. top-ups never shorten it
	float NextAttempt(float interval, bool anyEligible, float cooldownLeft, const Hold* rolledRefused);
}
