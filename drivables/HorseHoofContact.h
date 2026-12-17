#pragma once
#include <cstdint>
class Actor;
class TESObjectREFR;
namespace HorseHoofContact
{
	struct Surface {
		uint32_t refID = 0, generation = 0, serial = 0, landTexture = 0;
		uintptr_t cell = 0;
		float age = 0, x = 0, y = 0, z = 0, nx = 0, ny = 0, nz = 1;
		int material = -1;
		bool known = false, water = true;
	};
	struct Wetting {
		float seconds = 10.0f, stepGain = 0.6f;
	};
	bool ReadSurface(unsigned slot, Surface& out);
	void BeginFrame(float dt, bool playing);
	void Update(unsigned slot, Actor* horse, Actor* rider, bool eligible, float speed = 0, Wetting wetting = {}, bool hardStop = false);
	void Capture(unsigned slot, TESObjectREFR* horse);
	void Clear(unsigned slot);
	void Reset(const char* reason);
}
