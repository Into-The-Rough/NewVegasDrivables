#pragma once
#include <cstdint>

struct NiVector3;

namespace Drivables {
	struct Config;
}

namespace Drivables::ContextActionAudio {
	enum class Cue {
		Repair,
		Restore,
		Install,
		Petrol,
		Cells,
		Coolant,
		Burner,
		Storage,
		Ramp,
		Wash,
		Feed,
		Brush,
		Saddlebags,
		Untether,
		Cart,
		Trailer,
		Mount,
		Dismount,
		Motorcycle,
		Bicycle,
		Skateboard,
		HatchOpen,
		HatchClose,
		Stimpak
	};

	const char* Path(Cue cue);
	void Play(std::uint32_t refID, Cue cue);
	void PlayAt(const NiVector3& position, Cue cue);
	void Acknowledge(std::uint32_t horseID);
	void Boarding(std::uint32_t refID, const Config& config, bool entering, bool doorSound);
}
