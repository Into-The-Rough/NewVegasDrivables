#pragma once

#include "RoadsideFx.h"
#include <cstdint>

namespace Drivables::RoadsideSigns
{
	void Bind(unsigned char modIndex);
	void SetSaveCleanupReady(bool ready);
	bool Supports(unsigned baseID);
	TESObjectREFR* ResolveContact(std::uintptr_t body, std::uintptr_t shape,
		std::uintptr_t world, unsigned group, const float* point);
	//true once toppled, accepted also while this strike's replacement loads with the source's collision off
	bool Strike(TESObjectREFR* source, const RoadsideFx::Impact& impact, bool* accepted = nullptr);
	void Update(float dt);
	void Reset();
}
