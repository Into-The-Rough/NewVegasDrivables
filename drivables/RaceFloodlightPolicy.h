#pragma once
#include <cmath>

//where the course floodlights hang and how bright each burns. header only so a host harness can run it
namespace Drivables::RaceFloodlightPolicy {
	constexpr unsigned kMaxLamps = 8;

	struct Tuning {
		//game units along the course between lamps, their height over it and their reach
		float spacing = 4000.0f, height = 1400.0f, radius = 6400.0f;
		float strength = 1.6f;
		unsigned lamps = 5;
		float red = 1.0f, green = 0.93f, blue = 0.80f;
	};

	struct Layout {
		//the gap that tiles one lap exactly, so a lamp hangs over the same spot every lap
		float gap = 0, along = 0;
		int first = 0;
		unsigned lamps = 0;
	};

	struct Slot {
		float distance = 0, level = 0;
	};

	//lamps behind the player, the rest reach ahead
	constexpr float kBehind = 1.5f;

	inline Layout Lay(const Tuning& tuning, float length, float along)
	{
		Layout layout;
		layout.lamps = tuning.lamps < kMaxLamps ? tuning.lamps : kMaxLamps;
		if (!(length > 0) || !(tuning.spacing > 0) || !layout.lamps || !std::isfinite(along)) return {};
		float laps = std::floor(length / tuning.spacing + 0.5f);
		layout.gap = length / (laps < 1 ? 1 : laps);
		layout.along = along;
		layout.first = static_cast<int>(std::floor(along / layout.gap - kBehind)) + 1;
		return layout;
	}

	//each lamp takes the slot in the window that shares its number, so a lamp only changes place while it is out
	inline Slot SlotFor(const Layout& layout, unsigned lamp)
	{
		int count = static_cast<int>(layout.lamps);
		int offset = ((static_cast<int>(lamp) - layout.first) % count + count) % count;
		float distance = (layout.first + offset) * layout.gap;
		float in = (distance - layout.along) / layout.gap + kBehind;
		float out = static_cast<float>(count) - in;
		float level = in < out ? in : out;
		return {distance, level < 0 ? 0 : level > 1 ? 1
													: level};
	}

	inline float Warm(float warm, bool wanted, float step)
	{
		warm += wanted ? step : -step;
		return warm < 0 ? 0 : warm > 1 ? 1
									   : warm;
	}
}
