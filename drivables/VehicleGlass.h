#pragma once

#include "BonnetProfiles.h"
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace Drivables::VehicleGlass
{
	enum Panel : std::uint8_t
	{
		kNone = 0,
		kPrimary = 1,
		kSecondary = 2,
		kBody = 4,
		kRear = 8,
		kRearLeft = 16,
		kRearRight = 32,
	};

	struct ShapeContract
	{
		const char* name;
		std::uint8_t bit;
	};

	constexpr ShapeContract kShapes[] = {
		{"BucketLoaderGlassFront", kPrimary},
		{"BucketLoaderGlassSide", kSecondary},
		{"Type73606Glass", kPrimary},
		{"HighwaymanGlass", kPrimary},
		{"HighwaymanGlassFront", kPrimary},
		{"HighwaymanGlassLeft", kSecondary},
		{"HighwaymanGlassRight", kBody},
		{"HighwaymanGlassRear", kRear},
		{"HighwaymanGlassRearLeft", kRearLeft},
		{"HighwaymanGlassRearRight", kRearRight},
		{"HotrodGlass", kPrimary},
		{"CorvegaBodyGlass_DoorFL", kPrimary},
		{"CorvegaBodyGlass_DoorFR", kSecondary},
		{"CorvegaBodyGlass_Body", kBody},
		{"OldRustyGlass", kPrimary},
		{"DeathCarGlass", kPrimary},
		{"PatrolCarGlass", kPrimary},
		{"FlatbedGlass", kPrimary},
		{"DeSotoGlass_Front", kPrimary},
		{"DeSotoGlass_DoorFL", kSecondary},
		{"DeSotoGlass_DoorFR", kBody},
		{"DeSotoGlass_Rear", kRear},
		{"DeSotoGlass_RearLeft", kRearLeft},
		{"DeSotoGlass_RearRight", kRearRight},
		{"InterceptorGlassFront", kPrimary},
		{"InterceptorGlassDoorFL", kSecondary},
		{"InterceptorGlassDoorFR", kBody},
		{"InterceptorGlassQuarterL", kRearLeft},
		{"InterceptorGlassQuarterR", kRearRight},
		{"HummerGlassFront", kPrimary},
		{"HummerGlassLeft", kSecondary},
		{"HummerGlassRight", kBody},
		{"HummerGlassRearLeft", kRearLeft},
		{"HummerGlassRearRight", kRearRight},
		{"JeepArmyGlass_Front", kPrimary},
		{"KitGlass_Front", kPrimary},
		{"KitGlass_Left", kSecondary},
		{"KitGlass_Right", kBody},
		{"KitGlass_Rear", kRear},
		{"KitGlass_RearLeft", kRearLeft},
		{"KitGlass_RearRight", kRearRight},
	};
	constexpr std::size_t kShapeCount = sizeof(kShapes) / sizeof(kShapes[0]);
	constexpr std::size_t kPanelCapacity = 16;
	//panes a fitted glass part hangs in a car's empty windows
	constexpr char kFilmPrefix[] = "KitTint_";
	constexpr char kFittedPrefix[] = "KitGlass_";
	constexpr unsigned kOldRustyProfile = 0x000AF3;
	constexpr unsigned kPatrolProfile = 0x000B10;
	constexpr unsigned kDesotoProfile = 0x000C8C;
	constexpr unsigned kInterceptorProfile = 0x000C8A;
	constexpr unsigned kBucketLoaderProfile = 0xD42;
	constexpr unsigned kHummerProfile = 0x000CDA;
	constexpr unsigned kJeepArmyProfile = 0x000DD0;
	inline bool UsesMeshPicking(unsigned profileID)
	{
		unsigned profileLow = profileID & 0x00FFFFFF;
		return profileLow == kOldRustyProfile || profileLow == kPatrolProfile || profileLow == kDesotoProfile
			|| profileLow == kInterceptorProfile || profileLow == kHummerProfile || profileLow == kBucketLoaderProfile
			|| profileLow == kJeepArmyProfile || profileLow == HighwaymanBonnet::kProfileLow
			|| profileLow == DeathCarBonnet::kProfileLow || profileLow == CorvegaBonnet::kProfileLow
			|| profileLow == TruckBonnet::kProfileLow || profileLow == TruckArmyBonnet::kProfileLow
			|| profileLow == TruckFireBonnet::kProfileLow;
	}

	inline std::uint8_t BitForShape(const char* name)
	{
		if (!name) return kNone;
		for (const ShapeContract& shape : kShapes)
			if (!std::strcmp(name, shape.name)) return shape.bit;
		return kNone;
	}
}
