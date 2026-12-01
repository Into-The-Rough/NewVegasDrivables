#pragma once

#include "HorseExperiencePolicy.h"

namespace HorsePersonality
{
	enum class Kind { Curious, Steady, Reserved };
	inline Kind FromTraits(const HorseExperiencePolicy::State& traits)
	{
		if (traits.speed > traits.endurance && traits.speed > traits.nerve) return Kind::Curious;
		if (traits.nerve > traits.speed && traits.nerve > traits.endurance) return Kind::Reserved;
		return Kind::Steady;
	}
	inline const char* Name(Kind kind)
	{
		return kind == Kind::Curious ? "Curious" : kind == Kind::Reserved ? "Reserved" : "Steady";
	}
	inline const char* Name(const HorseExperiencePolicy::State& traits) { return Name(FromTraits(traits)); }
	inline float AttentionSettle(Kind kind)
	{
		return kind == Kind::Curious ? 0.35f : kind == Kind::Reserved ? 0.8f : 0.5f;
	}
}
