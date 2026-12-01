#pragma once
#include "HorseAffinity.h"
#include <cstdio>

namespace Drivables::HorseAffinity
{
	struct Display {
		char text[48] = {};
	};
	inline Display Describe(const View& view)
	{
		Display display;
		if (view.known)
			std::snprintf(display.text, sizeof(display.text), "Affinity: %s - %.0f%%",
				HorseAffinityPolicy::Label(view.stage), view.bond * 0.01);
		else std::snprintf(display.text, sizeof(display.text), "Affinity: Unavailable");
		return display;
	}
}
