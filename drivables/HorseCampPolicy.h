#pragma once

#include "HorsePersonality.h"
#include "HorseIdlePolicy.h"

namespace HorseCampPolicy
{
	inline std::uint32_t Seed(const HorseExperiencePolicy::State& traits)
	{
		return traits.speed | (traits.endurance << 8) | (traits.nerve << 16);
	}
	inline float Delay(const HorseExperiencePolicy::State& traits, std::uint32_t cycle, bool first)
	{
		float unit = static_cast<float>(HorseIdlePolicy::Mix(Seed(traits)
			^ ((cycle + 1) * 0x9E3779B9u)) & 0xFFFF) / 65535.0f;
		switch (HorsePersonality::FromTraits(traits)) {
		case HorsePersonality::Kind::Curious: return first ? 8 + 6 * unit : 12 + 8 * unit;
		case HorsePersonality::Kind::Reserved: return first ? 16 + 8 * unit : 24 + 14 * unit;
		default: return first ? 12 + 6 * unit : 18 + 12 * unit;
		}
	}
	inline std::uint8_t Select(const HorseExperiencePolicy::State& traits, std::uint32_t cycle,
		std::uint8_t previous, bool forage)
	{
		constexpr std::uint8_t weights[3][5] = { { 2, 6, 6, 1, 3 }, { 3, 3, 3, 3, 4 }, { 2, 2, 2, 4, 3 } };
		const auto* row = weights[static_cast<unsigned>(HorsePersonality::FromTraits(traits))];
		unsigned total = 0;
		unsigned count = forage ? 5 : 4;
		for (unsigned i = 0; i < count; ++i) if (i != previous) total += row[i];
		unsigned pick = HorseIdlePolicy::Mix(Seed(traits) ^ ((cycle + 1) * 0x6D2B79F5u)) % total;
		for (std::uint8_t i = 0; i < count; ++i) {
			if (i == previous) continue;
			if (pick < row[i]) return i;
			pick -= row[i];
		}
		return HorseIdlePolicy::kHeadShake;
	}
}
