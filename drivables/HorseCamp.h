#pragma once

#include "HorsePersonality.h"
#include <cstdint>

namespace Drivables::HorseCamp
{
	enum class Reason : std::uint8_t
	{
		NotSampled, HorseUnavailable, CellUnavailable, WorldUnavailable, Settling,
		SceneChanged, InvalidScale, NoCollisionGroup, GroundMiss, UnsupportedSurface,
		CellMismatch, Water, NoTexture, NoGrass, WrongMaterial, Snow, Available
	};
	struct Snapshot
	{
		bool active = false, observed = false, forage = false, current = false;
		unsigned landTextureID = 0;
		HorsePersonality::Kind personality = HorsePersonality::Kind::Steady;
		Reason reason = Reason::NotSampled;
		unsigned hitLayer = 0, hitOwnerID = 0;
		float groundGap = 0, normalZ = 0;
	};
	const char* ReasonText(Reason reason);
	void Update(float dt, bool gameplay);
	void Reset();
	bool Applies(unsigned refID);
	float Delay(unsigned refID, unsigned cycle, bool first);
	std::uint8_t Select(unsigned refID, unsigned cycle, std::uint8_t previous);
	Snapshot Read(unsigned refID);
}
