#pragma once

#include "HighwaymanBootProfile.h"
#include "OldRustyBootProfile.h"
#include "HotrodBootProfile.h"

namespace Drivables::BootProfiles
{
	struct Profile {
		unsigned profileLow, propLow;
		const char* node;
		const char* marker;
		const float* offset;
		float fullDamageHalfWidth, contactFront;
		//a body lies across the tub
		bool holdsBody;
	};
	inline constexpr float kDesotoCenterOffset[3] = {-39.455995f, 0.000010f, -7.904421f};
	inline constexpr Profile kProfiles[] = {
		{0x000B03, HighwaymanBoot::kProp, "HighwaymanBoot", HighwaymanBoot::kMarker,
			HighwaymanBoot::kCenterOffset, 61, -120, true},
		{0x000AF3, OldRustyBoot::kProp, "OldRustyBoot", OldRustyBoot::kMarker,
			OldRustyBoot::kCenterOffset, 57.24f, -120, true},
		{0x000ADF, HotrodBoot::kProp, "HotrodBoot", HotrodBoot::kMarker,
			HotrodBoot::kCenterOffset, 35.13f, -48, false},
		{0x000C8C, 0x000C9A, "DeSotoBoot", "DeSotoDeSotoBootDebris", kDesotoCenterOffset, 58, -145, true},
	};
	inline const Profile* Find(unsigned profile) {
		for (const auto& p : kProfiles) if (p.profileLow == (profile & 0x00FFFFFF)) return &p;
		return nullptr;
	}
	inline const Profile* FindProp(unsigned prop) {
		for (const auto& p : kProfiles) if (p.propLow == prop) return &p;
		return nullptr;
	}
}
