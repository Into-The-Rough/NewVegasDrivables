#pragma once
#include "drivables/HorseHoofContact.h"
#include "drivables/HorseHoofSurface.h"
#include <cmath>

namespace Drivables::HorseHoofAudio {
	enum class Bank : uint8_t {
		Generic,
		Stone,
		Broken,
		Dirt,
		Grass,
		Sand,
		Wood,
		Metal,
		Hollow,
		Sheet,
		Count
	};
	constexpr float kMaximumAge = .35f;

	enum class Material : int {
		Stone = 0,
		Dirt = 2,
		Grass = 4,
		Metal = 5,
		Wood = 9,
		HeavyStone = 10,
		HeavyMetal = 11,
		HeavyWood = 12,
		HollowMetal = 16,
		SheetMetal = 17,
		Sand = 18,
		BrokenConcrete = 19,
		VehicleBody = 20,
		VehicleSolid = 21,
		VehicleHollow = 22,
		Barrel = 23,
		SodaCan = 25
	};

	inline Bank MaterialBank(int material)
	{
		//fnv raw havok ids verified against 0x11a17f8, unassigned materials keep the generic hoof
		switch (static_cast<Material>(material)) {
			case Material::Stone:
			case Material::HeavyStone: return Bank::Stone;
			case Material::BrokenConcrete: return Bank::Broken;
			case Material::Dirt: return Bank::Dirt;
			case Material::Grass: return Bank::Grass;
			case Material::Sand: return Bank::Sand;
			case Material::Wood:
			case Material::HeavyWood: return Bank::Wood;
			case Material::Metal:
			case Material::HeavyMetal:
			case Material::VehicleBody:
			case Material::VehicleSolid: return Bank::Metal;
			case Material::HollowMetal:
			case Material::VehicleHollow: return Bank::Hollow;
			case Material::SheetMetal:
			case Material::Barrel:
			case Material::SodaCan: return Bank::Sheet;
			default: return Bank::Generic;
		}
	}

	inline Bank Select(const HorseHoofContact::Surface& surface, uint32_t actor,
		uint32_t generation, uintptr_t cell, float x, float y, float z)
	{
		if (!actor || !cell || surface.refID != actor || surface.generation != generation
			|| surface.cell != cell || !surface.serial || !surface.known || surface.water
			|| HorseHoofSurface::Snow(surface.landTexture) || !std::isfinite(surface.age)
			|| surface.age < 0 || surface.age > kMaximumAge) return Bank::Generic;
		float dx = x - surface.x, dy = y - surface.y, dz = z - surface.z;
		float distance = dx * dx + dy * dy + dz * dz;
		if (!std::isfinite(distance) || distance > 128 * 128) return Bank::Generic;
		return MaterialBank(surface.material);
	}
}
