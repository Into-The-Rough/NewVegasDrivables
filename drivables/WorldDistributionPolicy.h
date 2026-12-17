#pragma once
#include <cstdint>

namespace Drivables::WorldDistributionPolicy
{
	constexpr unsigned kLegacyCount = 3;
	constexpr unsigned kNoveltyCount = 8;
	constexpr unsigned kRoadCount = 10;
	constexpr unsigned kClinicCount = 11;
	constexpr unsigned kMcCarranCount = 13;
	constexpr unsigned kBoatCount = 14;
	constexpr unsigned kCampGolfCount = 15;
	constexpr unsigned kHighwayCount = 16;
	constexpr unsigned kVertibirdCount = 17;
	constexpr unsigned kCorvegaCount = 18;
	constexpr unsigned kB29Count = 19;
	constexpr unsigned kApocalypticBuggyCount = 20;
	constexpr unsigned kType736Count = 21;
	constexpr unsigned kHighwaymanCount = 22;
	constexpr unsigned kHopperCount = 24;
	constexpr unsigned kHoverBikeCount = 25;
	constexpr unsigned kHotrodCount = 26;
	constexpr unsigned kTruckCount = 28;
	constexpr unsigned kDeathCarCount = 29;
	constexpr unsigned kInterceptorCount = 30;
	constexpr unsigned kDeSotoCount = 31;
	constexpr unsigned kPershingCount = 32;
	constexpr unsigned kAlienCount = 33;
	constexpr unsigned kCommonwealthCount = 34;
	constexpr unsigned kMotorChariotCount = 36;
	constexpr unsigned kTrailerCount = 40;
	constexpr unsigned kArmyTruckCount = 43;
	constexpr unsigned kFireTruckCount = 45;
	constexpr unsigned kKhanLab = 45, kKhanLonghouse = 46;
	constexpr unsigned kKhanCount = 47;
	constexpr unsigned kFighterJet = 47;
	constexpr unsigned kFighterJetCount = 48;
	constexpr unsigned kHovercraft = 48;
	constexpr unsigned kHovercraftCount = 49;
	constexpr unsigned kTandem188 = 49;
	constexpr unsigned kTandemCount = 50;
	constexpr unsigned kFusionFlea = 50;
	constexpr unsigned kCount = 51;
	constexpr unsigned kTruckFireSearchlightA = 43;
	constexpr unsigned kTruckFireSearchlightB = 44;
	constexpr unsigned kTruckArmySearchlightA = 40;
	constexpr unsigned kTruckArmySearchlightB = 41;
	constexpr unsigned kTruckArmySearchlightC = 42;
	constexpr unsigned kMarineAPC = 34;
	constexpr unsigned kMotorChariot = 35;
	constexpr unsigned kWoodenCart188 = 36;
	constexpr unsigned kWoodenCartGrub = 37;
	constexpr unsigned kTrailerForlornHope = 38;
	constexpr unsigned kTrailerCampGolf = 39;
	constexpr unsigned kCommonwealth = 33;
	constexpr unsigned kAlien = 32;
	constexpr unsigned kPershing = 31;
	constexpr unsigned kDeSoto = 30;
	constexpr unsigned kInterceptor = 29;
	constexpr unsigned kDeathCar = 28;
	constexpr unsigned kTruckJunction = 26;
	constexpr unsigned kTruckPowder = 27;
	static_assert(kCount <= 60, "placement preferences and quest gates must fit in 64 bits");
	constexpr unsigned kHotrod = 25;
	constexpr unsigned kHoverBike = 24;
	constexpr std::uint8_t kInitialized = 1;
	constexpr std::uint8_t kClaimed = 2;
	constexpr std::uint8_t kRecovered = 4;
	constexpr std::uint8_t kFuelSeeded = 8;
	constexpr std::uint8_t kScrapped = 16;
	constexpr std::uint32_t kVehicleIDs[kCount] = {0xC40, 0xC42, 0xC1D, 0xC45, 0xC47, 0xC49, 0xC4B, 0xC4D, 0xC4F, 0xC51, 0xC53, 0xC55, 0xC57, 0xC16, 0xC5A, 0xC5D, 0xC5F, 0xCA3, 0xC3B, 0xCA6, 0xCA8, 0xCAA, 0xCAD, 0xCAF, 0xCB1, 0xCB3, 0xCB8, 0xCBA, 0xCBC, 0xCC0, 0xCC5, 0xCC7, 0xCC9, 0xCD0, 0xCE0, 0xCE6, 0xD20, 0xD22, 0xD24, 0xD26, 0xD72, 0xD74, 0xD76, 0xD78, 0xD7A, 0xDC8, 0xDCA, 0xDA3, 0xE4A, 0xE4E, 0xE1A};
	//placements without an enable parent switch their own reference
	constexpr std::uint32_t kParentIDs[kCount] = {0xC41, 0xC43, 0xC44, 0xC46, 0xC48, 0xC4A, 0xC4C, 0xC4E, 0xC50, 0xC52, 0xC54, 0xC56, 0xC58, 0xC59, 0xC5B, 0xC5E, 0xC60, 0xCA4, 0xCA5, 0xCA7, 0xCA9, 0xCAB, 0xCAE, 0xCB0, 0xCB2, 0xCB4, 0xCB9, 0xCBB, 0xCBD, 0xCC1, 0xCC6, 0xCC8, 0xCCA, 0xCD1, 0xCE1, 0xCE7, 0xD21, 0xD23, 0xD25, 0xD27, 0xD73, 0xD75, 0xD77, 0xD79, 0xD7B, 0xDC9, 0xDCB, 0xDA3, 0xE4A, 0xE4E, 0xE1A};
	constexpr unsigned kHopperVault21 = 22;
	constexpr unsigned kHopperNovac = 23;
	constexpr unsigned kHighwayman = 21;
	constexpr unsigned kType736 = 20;
	constexpr unsigned kApocalypticBuggy = 19;
	constexpr unsigned kB29 = 18;
	constexpr unsigned kCorvega = 17;
	constexpr unsigned kVertibird = 16;
	constexpr unsigned kBoat = 13;
	constexpr unsigned kMotorbike = 1;
	constexpr unsigned kSearchlightPlane = 2;
	constexpr unsigned kOldRustyCar = 8;
	constexpr unsigned kPatrolCar = 9;
	constexpr unsigned kHighwayPatrolCar = 15;

	//indices are persisted in dwpl
	struct Placement {
		std::uint32_t ref, base;
	};
	constexpr Placement kPickups[] = {{0xE79, 0xE77}, {0xE7B, 0xE77}, {0xE7C, 0xE75}, {0xE7E, 0xE75}, {0xE7F, 0xE75}};
	constexpr Placement kMounts[] = {{0xE86, 0xE84}, {0xE87, 0xE84}, {0xE88, 0xE85}, {0xE89, 0xE85}};
	constexpr unsigned kMountStart = sizeof(kPickups) / sizeof(*kPickups);
	constexpr unsigned kMountCount = sizeof(kMounts) / sizeof(*kMounts);
	constexpr unsigned kFleaBit = kMountStart + kMountCount;
	constexpr std::uint32_t kHiddenMask = (1u << (kFleaBit + 1)) - 1;
	constexpr std::uint32_t kClaimMask = ((1u << kMountCount) - 1) << kMountStart;
	constexpr unsigned kClaimShift = 16;
	static_assert(kFleaBit < kClaimShift);

	constexpr bool ValidSwitches(std::uint32_t bits)
	{
		return !(bits & ~(kHiddenMask | (kClaimMask << kClaimShift))) && !(bits & (bits >> kClaimShift));
	}

	constexpr bool ReplacesScenery(unsigned placement)
	{
		switch (placement) {
			case kSearchlightPlane:
			case kVertibird:
			case kHighwayman:
			case kDeathCar:
			case kTruckJunction:
			case kTruckPowder:
			case kTruckArmySearchlightA:
			case kTruckArmySearchlightB:
			case kTruckArmySearchlightC:
			case kTruckFireSearchlightA:
			case kTruckFireSearchlightB:
				return true;
			default: return false;
		}
	}

	constexpr std::uint32_t CoverParent(unsigned placement)
	{
		switch (placement) {
		case kMarineAPC: return 0xCE4;
		case kHotrod: return 0xCB7;
		case kInterceptor: return 0xCC4;
		case kPershing: return 0xCD7;
		case kCommonwealth: return 0xCD4;
		default: return 0;
		}
	}

	constexpr bool Valid(std::uint8_t state)
	{
		if (state & kScrapped) {
			if (!(state & kClaimed)) return false;
			state &= ~kScrapped;
		}
		if (state & kFuelSeeded) {
			if (!(state & kInitialized)) return false;
			state &= ~kFuelSeeded;
		}
		return state == 0 || state == kInitialized || state == (kInitialized | kClaimed)
			|| state == (kInitialized | kClaimed | kRecovered);
	}

	//the crash pose is fitted to the site as the game ships it: the wreck scenery in its place and the land this high under the aircraft
	constexpr std::uint32_t kCrashWreck = 0x1546D8;
	constexpr float kCrashPose[3] = {5262.94f, -122491.94f, 7538.0f};
	constexpr float kCrashWreckPose[3] = {5207.9f, -122462.07f, 7260.66f};
	constexpr float kCrashLand = 7435.0f;
	constexpr float kCrashSiteDrift = 96.0f;
	constexpr float kCrashPad[3] = {7475.0f, -121375.0f, 8054.0f};

	inline bool AtVertibirdCrash(float x, float y, float z)
	{
		float dx = x - kCrashPose[0], dy = y - kCrashPose[1], dz = z - kCrashPose[2];
		return dx * dx + dy * dy + dz * dz <= 650.0f * 650.0f;
	}

	constexpr bool AtCrashWreck(float x, float y, float z)
	{
		float dx = x - kCrashWreckPose[0], dy = y - kCrashWreckPose[1], dz = z - kCrashWreckPose[2];
		return dx * dx + dy * dy + dz * dz <= kCrashSiteDrift * kCrashSiteDrift;
	}

	constexpr bool OnCrashLand(float land)
	{
		return land - kCrashLand <= kCrashSiteDrift && kCrashLand - land <= kCrashSiteDrift;
	}

	//the boats and the jet keep the reserve they are first found with
	constexpr bool SeedsFuel(unsigned placement)
	{
		return placement != kBoat && placement != kFighterJet && placement != kHovercraft;
	}

	//a horse cart answers to its own switch, the placements master is for vehicles
	constexpr bool Mastered(unsigned placement)
	{
		return placement != kWoodenCart188 && placement != kWoodenCartGrub;
	}

	constexpr bool Enabled(std::uint8_t state, bool master, bool placement)
	{
		return (state & kInitialized) && !(state & kScrapped) && ((state & kClaimed) || (master && placement));
	}

	constexpr bool CanRepair(unsigned required, float skill)
	{
		return required != 0 && skill >= required;
	}
}
