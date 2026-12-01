#pragma once

namespace HorseRearJumpAssets {
	inline constexpr bool assetReady = true;
	inline constexpr bool swimAssetsReady = true;
	inline constexpr char horseReadyFile[] = "rear_jump_ready.kf";
	inline constexpr char riderReadyFile[] = "SpecialIdle_DrvHorse_Rider_RearJumpReady.kf";
	inline constexpr char horseJumpFile[] = "rear_jump.kf";
	inline constexpr char riderJumpFile[] = "SpecialIdle_DrvHorse_Rider_RearJump.kf";
	inline constexpr char riderSwimForwardFile[] = "SpecialIdle_DrvHorse_Rider_SwimForward.kf";
	inline constexpr char riderSwimIdleFile[] = "SpecialIdle_DrvHorse_Rider_SwimIdle.kf";
	inline constexpr char horseReady[] = "drivables\\hap_horse\\actions\\rear_jump_ready.kf";
	inline constexpr char riderReady[] = "characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_RearJumpReady.kf";
	inline constexpr char horseJump[] = "drivables\\hap_horse\\actions\\rear_jump.kf";
	inline constexpr char riderJump[] = "characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_RearJump.kf";
	inline constexpr char riderSwimForward[] = "characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_SwimForward.kf";
	inline constexpr char riderSwimIdle[] = "characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_SwimIdle.kf";
	inline constexpr float readyDuration = 52.0f / 30.0f;
	inline constexpr float duration = 36.0f / 30.0f;
	inline constexpr float launchTime = 4.0f / 30.0f;
	inline constexpr float minimumLanding = 22.0f / 30.0f;
	//the authored ready pose holds through frame 24; phase bounds are normalized
	inline constexpr float windowBegin = 18.0f / 52.0f;
	inline constexpr float windowEnd = 21.0f / 52.0f;
	inline constexpr float maximumReleaseDelay = 2.0f / 30.0f;
	//normalized against readyDuration; the measured time tolerance is 1/120 second
	inline constexpr float maximumPhaseDifference = 1.0f / 208.0f;
	inline constexpr float swimForwardDuration = 32.0f / 30.0f;
	inline constexpr float swimIdleDuration = 46.0f / 30.0f;
	inline constexpr float swimRate = 1.0f;
}
