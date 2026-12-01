#pragma once
#include "HorsePersonality.h"
#include "HorseCoat.h"
#include <cstdio>

namespace Drivables::HorseCompanionDisplay
{
	struct View {
		char personality[40] = {};
		char condition[96] = {};
	};
	inline View Describe(const HorseExperiencePolicy::State& traits, const HorseCoat::View& coat, bool loaded)
	{
		View out;
		std::snprintf(out.personality, sizeof(out.personality), "Personality: %s", HorsePersonality::Name(traits));
		const char* dirt = coat.dirt >= .65f ? "Dusty" : coat.dirt >= .15f ? "Light dust" : "Clean";
		if (!coat.enabled) std::snprintf(out.condition, sizeof(out.condition), "Coat effects off");
		else if (!loaded) std::snprintf(out.condition, sizeof(out.condition), "Stored coat: %s", dirt);
		else if (!coat.sampled) std::snprintf(out.condition, sizeof(out.condition), "Coat: Awaiting observation");
		else std::snprintf(out.condition, sizeof(out.condition), "Coat: %s%s%s", dirt,
			coat.wet > .55f ? " | Wet" : coat.wet > .05f ? " | Damp" : "",
			coat.sweat > .55f ? " | Sweaty" : coat.sweat > .15f ? " | Light sweat" : "");
		return out;
	}
}
