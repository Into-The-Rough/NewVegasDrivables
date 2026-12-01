#pragma once

#include <cmath>

//a skateboard pack clip's foot brought onto the deck: how far its ankle moves along the deck's up. a foot standing on the
//board is held to it, one lifted on purpose or reaching for the ground beside the board keeps its clip
namespace DeckFootPlant {
	//units the stand pose carries each ankle over the rider's root, the pose the height trim is fitted to
	constexpr float kStandAnkleL = 7.4f, kStandAnkleR = 8.1f;
	//units over its planted height a foot is held in full, and from where one lifted on purpose is let go
	constexpr float kHold = 4.0f, kLoose = 9.0f;
	//the same under it, a foot stepping down to the ground is let go
	constexpr float kSunkHold = 6.0f, kSunkLoose = 10.0f;
	//units across the deck from its centre line a foot is on the board, and from where it is beside it
	constexpr float kOnDeck = 6.0f, kBeside = 10.0f;

	//1 up to hold, easing to 0 at loose
	inline float Fade(float value, float hold, float loose)
	{
		if (value <= hold) return 1.0f;
		if (value >= loose) return 0;
		float t = (loose - value) / (loose - hold);
		return t * t * (3.0f - 2.0f * t);
	}

	//excess is the ankle's height over the deck less its planted height, across its distance from the deck's centre line
	inline float Weight(float excess, float across)
	{
		if (!std::isfinite(excess) || !std::isfinite(across)) return 0;
		float reach = excess >= 0 ? Fade(excess, kHold, kLoose) : Fade(-excess, kSunkHold, kSunkLoose);
		return reach * Fade(std::fabs(across), kOnDeck, kBeside);
	}

	//units the ankle moves along the deck's up, negative lowers it
	inline float Shift(float excess, float across) { return -excess * Weight(excess, across); }
}
