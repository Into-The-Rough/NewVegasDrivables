#pragma once

#include "Config.h"
#include <string>

namespace Drivables::VehicleAddons::Policy
{
	template<class T> struct Setting
	{
		const char* key;
		T Config::* member;
	};

	inline constexpr Setting<bool> kBool[] = {
		{"bAutoHeadlights", &Config::autoHeadlights},
		{"bFitShortDriver", &Config::fitShortDriver},
		{"bHornNPCReactions", &Config::hornNpcReactions},
		{"bRiderLoad", &Config::riderLoad},
		{"bRiderLimbs", &Config::riderLimbs},
		{"bVehicleDeformation", &Config::vehicleDeformation},
		{"bHorseMapMarker", &Config::horseMapMarker},
		{"bHorseGreetings", &Config::horseGreetings},
		{"bHorseRecoverySounds", &Config::horseRecoverySounds},
		{"bMountViewSteer", &Config::mountViewSteer},
		{"bWorldPlacements", &Config::worldPlacements},
		{"bWorldBicycle", &Config::worldBicycle},
		{"bWorldMotorbike", &Config::worldMotorbike},
		{"bWorldPlane", &Config::worldPlane},
		{"bWorldWheelchairClinic", &Config::worldWheelchairClinic},
		{"bWorldSkateboardNorth", &Config::worldSkateboardNorth},
		{"bWorldSkateboardEast", &Config::worldSkateboardEast},
		{"bWorldSkateboardNellis", &Config::worldSkateboardNellis},
		{"bWorldPogo", &Config::worldPogo},
		{"bWorldUnicycle", &Config::worldUnicycle},
		{"bWorldOldRustyCar", &Config::worldOldRustyCar},
		{"bWorldPatrolCar", &Config::worldPatrolCar},
		{"bWorldGolfCart", &Config::worldGolfCart},
		{"bWorldPatrolCarHighway", &Config::worldPatrolCarHighway},
		{"bWorldWheelchairMcCarran", &Config::worldWheelchairMcCarran},
		{"bWorldBicycleMcCarran", &Config::worldBicycleMcCarran},
		{"bWorldBoat", &Config::worldBoat},
		{"bWorldVertibird", &Config::worldVertibird},
		{"bWorldCorvega", &Config::worldCorvega},
		{"bWorldB29", &Config::worldB29},
		{"bWorldApocalypticBuggy", &Config::worldApocalypticBuggy},
		{"bWorldHotrod", &Config::worldHotrod},
		{"bWorldTruckJunction", &Config::worldTruckJunction},
		{"bWorldTruckPowder", &Config::worldTruckPowder},
		{"bWorldArmyTrucks", &Config::worldArmyTrucks},
		{"bWorldFireTrucks", &Config::worldFireTrucks},
		{"bWorldDeathCar", &Config::worldDeathCar},
		{"bWorldInterceptor", &Config::worldInterceptor},
		{"bWorldDeSoto", &Config::worldDeSoto},
		{"bWorldPershing", &Config::worldPershing},
		{"bWorldCommonwealthTank", &Config::worldCommonwealthTank},
		{"bWorldAlienCraft", &Config::worldAlienCraft},
		{"bHorseAffinityReducedMotion", &Config::horseAffinityReducedMotion},
		{"bDamageFx", &Config::damageFx},
		{"bCombatDamage", &Config::combatDamage},
		{"bDriveByWeapons", &Config::driveByWeapons},
		{"bDriveByAllWeapons", &Config::driveByAllWeapons},
		{"bRunOverInteraction", &Config::runOverInteraction},
		{"bPedestrianAvoidance", &Config::pedestrianAvoidance},
		{"bParkedBump", &Config::parkedBump},
		{"bCrashMarker", &Config::crashMarker},
		{"bCombatTarget", &Config::combatTarget},
		{"bAICombatTarget", &Config::aiCombatTarget},
	};

	inline constexpr Setting<UInt32> kUInt[] = {
		{"iHandlingPreset", &Config::handlingPreset},
		{"iKeyBoost", &Config::keyBoost},
		{"iKeyHandbrake", &Config::keyHandbrake},
		{"iKeyHorn", &Config::keyHorn},
		{"iKeyLights", &Config::keyLights},
		{"iKeyWeaponToggle", &Config::keyWeaponToggle},
		{"iKeyRadioToggle", &Config::keyRadioToggle},
		{"iKeyRadioNext", &Config::keyRadioNext},
		{"iKeyFlip", &Config::keyReset},
		{"iKeyIgnition", &Config::keyIgnition},
		{"iKeyConfigMenu", &Config::keyConfigMenu},
		{"iPadConfigMenu", &Config::padConfigMenu},
		{"iCameraMotion", &Config::cameraMotion},
		{"bRememberVehiclePOV", &Config::rememberVehiclePOV},
		{"bCameraDirector", &Config::cameraDirectorEnabled},
		{"bCameraRoadShake", &Config::cameraRoadShakeEnabled},
		{"bCameraImpactEffects", &Config::cameraImpactEffectsEnabled},
		{"bCameraDynamicFov", &Config::cameraDynamicFovEnabled},
		{"bCameraRoll", &Config::cameraRollEnabled},
		{"bCameraJumpSlowmo", &Config::cameraJumpSlowmoEnabled},
		{"sSteadyRiderRides", &Config::steadyRiderRides},
		{"sSteadyCameraRides", &Config::steadyCameraRides},
		{"iSpeedUnits", &Config::speedUnits},
		{"iRoadDashboardMode", &Config::roadDashboardMode},
		{"bSndRoll", &Config::sndRoll},
		{"bSndPitch", &Config::sndPitch},
		{"bSndIdle", &Config::sndIdle},
		{"iKeyHorseWhistle", &Config::keyHorseWhistle},
		{"iKeyLandingGear", &Config::keyLandingGear},
		{"iKeyWork", &Config::keyWork},
		{"iKeyPayload", &Config::keyPayload},
		{"iKeyCruise", &Config::keyCruise},
		{"iKeyLookBack", &Config::keyLookBack},
		{"bStingers", &Config::stingers},
		{"bRidePopups", &Config::ridePopups},
		{"bStuntXP", &Config::stuntXP},
		{"bRaceFlyby", &Config::raceFlyby},
		{"iHorseAffinityFeedback", &Config::horseAffinityFeedback},
		{"iKeyTrimToggle", &Config::keyTrimToggle},
		{"iKeyTrimUp", &Config::keyTrimUp},
		{"iKeyTrimDown", &Config::keyTrimDown},
		{"iKeyTrimIn", &Config::keyTrimIn},
		{"iKeyTrimOut", &Config::keyTrimOut},
		{"iKeyTrimReset", &Config::keyTrimReset},
		{"iKeySpawn", &Config::keySpawn},
		{"iKeyFlare", &Config::keyFlare},
		{"iKeyReset", &Config::keyReset},
		{"bProfileAudio", &Config::profileAudio},
		{"iPedestrianAvoidanceMaxActive", &Config::pedestrianAvoidanceMaxActive},
	};

	inline constexpr Setting<float> kFloat[] = {
		{"fLateralGripScale", &Config::lateralGripScale},
		{"fSpeedFov", &Config::speedFov},
		{"fCamPullback", &Config::camPullback},
		{"fMissileCameraChance", &Config::missileCameraChance},
		{"fRunOverMinSpeed", &Config::runOverMinSpeed},
		{"fRunOverDamageMinSpeed", &Config::runOverDamageMinSpeed},
		{"fRunOverDamageMult", &Config::runOverDamageMult},
		{"fRunOverForcePerMS", &Config::runOverForcePerMS},
		{"fCrashMinSpeed", &Config::crashMinSpeed},
		{"fStingerVolume", &Config::stingerVolume},
		{"fHorseAffinityVolume", &Config::horseAffinityVolume},
		{"fRunOverCooldown", &Config::runOverCooldown},
		{"fPedestrianScareDistance", &Config::pedestrianScareDistance},
		{"fHornNPCReactionRadius", &Config::hornNpcReactionRadius},
		{"fHornNPCReactionCooldown", &Config::hornNpcReactionCooldown},
	};

	template<class T, size_t N>
	bool Contains(const Setting<T> (&settings)[N], const std::string& key)
	{
		for (const auto& setting : settings) if (key == setting.key) return true;
		return false;
	}

	inline bool IsGlobalKey(const std::string& key)
	{
		return key.compare(0, 4, "iKey") == 0 || key == "iCombatTargetForm" || key == "sAiDriverRef"
			|| key == "sChaseDriverRef" || key == "sAiTestRoute"
			|| Contains(kBool, key) || Contains(kUInt, key) || Contains(kFloat, key);
	}

	template<class T, size_t N>
	void Copy(const Setting<T> (&settings)[N], Config& output, const Config& global)
	{
		for (const auto& setting : settings) output.*(setting.member) = global.*(setting.member);
	}

	inline void Apply(Config& output, const Config& global)
	{
		Copy(kBool, output, global);
		Copy(kUInt, output, global);
		Copy(kFloat, output, global);
	}
}
