#pragma once

#include "HighwaymanBonnetProfile.h"
#include "CorvegaBonnetProfile.h"
#include "OldRustyBonnetProfile.h"
#include "PatrolBonnetProfile.h"
#include "TruckBonnetProfile.h"
#include "TruckArmyBonnetProfile.h"
#include "TruckFireBonnetProfile.h"
#include "DeathCarBonnetProfile.h"

namespace Drivables::BonnetProfiles
{
	struct Profile
	{
		unsigned profileLow;
		unsigned propLow;
		const char* node;
		const char* marker;
		const float* centerOffset;
		float contactMinimumX;
		float liftScale;
		bool containerProp;
		unsigned latchGraceMs;
	};
	inline constexpr float kInterceptorCenterOffset[3] = {57.140522f, -0.000006f, -2.530676f};
	inline constexpr float kDesotoCenterOffset[3] = {55.467567f, -0.000010f, -5.509574f};
	inline constexpr float kJeepArmyCenterOffset[3] = {37.576069f, 0.000000f, -3.537209f};
	inline constexpr Profile kProfiles[] = {
		{HighwaymanBonnet::kProfileLow, HighwaymanBonnet::kPropLow,
			HighwaymanBonnet::kNode, "HighwaymanBonnetDebris", HighwaymanBonnet::kCenterOffset,
			HighwaymanBonnet::kHitMinimum[0], 1.0f, false, 0},
		{CorvegaBonnet::kProfileLow, CorvegaBonnet::kPropLow,
			CorvegaBonnet::kNode, "CorvegaHoodProp", CorvegaBonnet::kCenterOffset,
			CorvegaBonnet::kContactMinimumX, 1.2f, true, 750},
		{OldRustyBonnet::kProfileLow, OldRustyBonnet::kPropLow,
			OldRustyBonnet::kNode, "OldRustyBonnetDebris", OldRustyBonnet::kCenterOffset,
			OldRustyBonnet::kContactMinimumX, 1.2f, false, 750},
		{PatrolBonnet::kProfileLow, PatrolBonnet::kPropLow,
			PatrolBonnet::kNode, "PatrolBonnetDebris", PatrolBonnet::kCenterOffset,
			PatrolBonnet::kContactMinimumX, 1.2f, false, 750},
		{TruckBonnet::kProfileLow, TruckBonnet::kPropLow,
			TruckBonnet::kNode, "TruckBonnetDebris", TruckBonnet::kCenterOffset,
			TruckBonnet::kContactMinimumX, 1.8f, false, 750},
		{TruckArmyBonnet::kProfileLow, TruckArmyBonnet::kPropLow,
			TruckArmyBonnet::kNode, "TruckArmyBonnetDebris", TruckArmyBonnet::kCenterOffset,
			TruckArmyBonnet::kContactMinimumX, 1.8f, false, 750},
		{TruckFireBonnet::kProfileLow, TruckFireBonnet::kPropLow,
			TruckFireBonnet::kNode, "TruckFireBonnetDebris", TruckFireBonnet::kCenterOffset,
			TruckFireBonnet::kContactMinimumX, 1.8f, false, 750},
		{DeathCarBonnet::kProfileLow, DeathCarBonnet::kPropLow,
			DeathCarBonnet::kNode, "DeathCarBonnetDebris", DeathCarBonnet::kCenterOffset,
			DeathCarBonnet::kContactMinimumX, 1.3f, false, 750},
		{0x000C8A, 0x000C90, "Hood", "interceptor_bonnet", kInterceptorCenterOffset, 63.963997f, 1.2f, false, 750},
		{0x000C8C, 0x000C95, "Hood", "DeSotoHoodDebris", kDesotoCenterOffset, 78.935132f, 1.2f, false, 750},
		{0x000DD0, 0x000DD2, "Hood", "JeepArmyHoodDebris", kJeepArmyCenterOffset, 22.864540f, 1.2f, false, 750},
	};
	inline const Profile* Find(unsigned profileID)
	{
		for (const auto& profile : kProfiles)
			if (profile.profileLow == (profileID & 0x00FFFFFF)) return &profile;
		return nullptr;
	}
	inline const Profile* FindProp(unsigned propLow)
	{
		for (const auto& profile : kProfiles)
			if (profile.propLow == propLow) return &profile;
		return nullptr;
	}
}
