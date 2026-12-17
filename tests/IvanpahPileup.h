#pragma once
#include "dynamics/RaceCore.h"

namespace IvanpahPileup {
	inline constexpr float distance[] = {14559, 15034, 14824};
	inline constexpr float lateral[] = {108.4f, -338.2f, -122.9f};
	inline constexpr float heading[] = {4.961f, 5.087f, 5.219f};
	inline constexpr RaceCore::Point positions[] = {
		{-51704.2f, -87418.7f, 5174.4f}, {-52316.1f, -87709.7f, 5237.2f}, {-52007.5f, -87590.1f, 5197.1f}
	};
	inline constexpr RaceCore::Personality people[] = {
		{.87f, .47f, .05f, .82f}, {.42f, .20f, 0, .33f}, {.35f, .65f, .52f, .69f}
	};
}
