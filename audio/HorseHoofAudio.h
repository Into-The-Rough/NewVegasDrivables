#pragma once
#include <cstdint>

class TESSound;
struct Sound;
struct NiVector3;

namespace HorseHoofContact {
	struct Surface;
}

namespace Drivables::HorseHoofAudio {
	void Bind(TESSound* sound);
	void Clear(unsigned slot);
	void Tick(float dt);
	void Publish(unsigned slot, uint32_t actor, uint32_t generation, uintptr_t cell,
		const NiVector3& position, const HorseHoofContact::Surface& surface);
	bool Initialize(uint32_t actor, TESSound* sound, Sound& handle, uint32_t flags);
}
