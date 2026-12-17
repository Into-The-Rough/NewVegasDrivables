#pragma once

#include "VehicleAddonPolicy.h"
#include <algorithm>
#include <string>
#include <vector>

//global camera and display values an add-on vehicle starts from, one its own vehicle.ini sets stays the pack's
namespace Drivables::VehicleAddons::Defaults {
	using Policy::Setting;

	inline constexpr Setting<bool> kBool[] = {
		{"bCamDirector", &Config::camDirector},
		{"bDeckTrickBanners", &Config::deckTrickBanners},
	};

	inline constexpr Setting<UInt32> kUInt[] = {
		{"bCamMountBehind", &Config::camMountBehind},
		{"bCamExitKeepsLook", &Config::camExitKeepsLook},
		{"iSlowmoTiming", &Config::slowmoTiming},
		{"bDrivingHeadingStrip", &Config::drivingHeadingStrip},
		{"bDrivingNativeCompass", &Config::drivingNativeCompass},
		{"bVehicleDust", &Config::vehicleDust},
		{"bGlassRain", &Config::glassRain},
	};

	inline constexpr Setting<float> kFloat[] = {
		{"fCamAccelStretch", &Config::camAccelStretch},
		{"fCamBrakeDive", &Config::camBrakeDive},
		{"fCamSpeedShake", &Config::camSpeedShake},
		{"fCamSurgeFov", &Config::camSurgeFov},
		{"fCamSwingSpeed", &Config::camSwingSpeed},
		{"fCamLookCorner", &Config::camLookCorner},
		{"fCamRecentreDelay", &Config::camRecentreDelay},
		{"fCamRecentreRate", &Config::camRecentreRate},
		{"fCamRecentreMaxRate", &Config::camRecentreMaxRate},
		{"fCamRecentreSpeedMin", &Config::camRecentreSpeedMin},
		{"fCamRecentreSpeedFull", &Config::camRecentreSpeedFull},
		{"fCamFrameGap", &Config::camFrameGap},
		{"fCamFrameGapNear", &Config::camFrameGapNear},
		{"fCamFrameGapFar", &Config::camFrameGapFar},
		{"fCamPitchNear", &Config::camPitchNear},
		{"fCamPitchMid", &Config::camPitchMid},
		{"fCamPitchFar", &Config::camPitchFar},
		{"fCamFrameSpeedGap", &Config::camFrameSpeedGap},
		{"fCamFramePivotAbove", &Config::camFramePivotAbove},
		{"fCamFrameAimHeight", &Config::camFrameAimHeight},
		{"fCamFrameTallFrom", &Config::camFrameTallFrom},
		{"fCamFrameSize", &Config::camFrameSize},
		{"fCamFrameSizeFloor", &Config::camFrameSizeFloor},
		{"fCamOrbitLowBoom", &Config::camOrbitLowBoom},
		{"fCamOrbitLowDrop", &Config::camOrbitLowDrop},
		{"fCamOrbitLowAngle", &Config::camOrbitLowAngle},
		{"fCamOrbitHighBoom", &Config::camOrbitHighBoom},
		{"fCamOrbitHighAngle", &Config::camOrbitHighAngle},
		{"fCamOrbitTopAngle", &Config::camOrbitTopAngle},
		{"fCamOrbitFloor", &Config::camOrbitFloor},
		{"fPadLookDeadzone", &Config::padLookDeadzone},
		{"fPadLookRelease", &Config::padLookRelease},
		{"fCamRollSteer", &Config::camRollSteer},
		{"fCamRollBank", &Config::camRollBank},
		{"fCamRollMax", &Config::camRollMax},
		{"fCamDirectorMaxDist", &Config::camDirectorMaxDist},
		{"fCamDirectorOrbit", &Config::camDirectorOrbit},
		{"fSlowmoJump", &Config::slowmoJump},
		{"fSlowmoMinAir", &Config::slowmoMinAir},
		{"fSlowmoMaxTime", &Config::slowmoMaxTime},
		{"fSlowmoMinVz", &Config::slowmoMinVz},
		{"fSlowmoMinFlight", &Config::slowmoMinFlight},
		{"fImpactBlur", &Config::impactBlur},
		{"fTakeControlMassMax", &Config::takeControlMassMax},
		{"fTakeControlSpeedMax", &Config::takeControlSpeedMax},
	};

	inline bool IsKey(const std::string& key)
	{
		return Policy::Contains(kBool, key) || Policy::Contains(kUInt, key) || Policy::Contains(kFloat, key);
	}

	template<class T, size_t N>
	void Copy(const Setting<T> (&settings)[N], Config& output, const Config& global, const std::vector<std::string>& own)
	{
		for (const auto& setting : settings)
			if (std::find(own.begin(), own.end(), setting.key) == own.end()) output.*(setting.member) = global.*(setting.member);
	}

	inline void Apply(Config& output, const Config& global, const std::vector<std::string>& own)
	{
		Copy(kBool, output, global, own);
		Copy(kUInt, output, global, own);
		Copy(kFloat, output, global, own);
	}
}
