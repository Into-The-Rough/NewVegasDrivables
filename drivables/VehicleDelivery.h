#pragma once

#include "nvse/GameObjects.h"
#include "Config.h"

namespace Drivables::VehicleDelivery
{
	const char* Refusal(UInt32 baseFormID);
	const char* DebugRefusal(UInt32 baseFormID);
	UInt32 DeliverReward(UInt32 baseFormID, const char** failure);
	bool Retrieve(UInt32 refID, const char*& failure);
	//radius of the base's authored footprint around its datum
	float FootprintRadius(TESForm* base);
	bool FindSpawnAhead(PlayerCharacter* pc, TESForm* base, NiVector3& point, float& pitch, float& roll);
	//the rest height over a floor, the authored bound below the datum plus the drop, a
	//spawned hull also counts its collision shape below the datum
	float RestZ(TESForm* base, const Config& profile, float floor, TESObjectREFR* hull = nullptr);
	//moves at to the nearest footprint for the base that sits flat and clear of statics and
	//fleet, ringing out to searchRadius and off the circle around the player, z at the rest
	//height over the fitted ground plane, the plane's pitch, roll and centre height for the
	//heading, false leaves at untouched
	bool ClearGround(PlayerCharacter* pc, TESForm* base, const Config& profile, NiVector3& at,
		float heading, float searchRadius, float avoidRadius, float* outPitch = nullptr,
		float* outRoll = nullptr, float* outPlane = nullptr, float maxTilt = 0, bool diagnostics = false,
		float searchedRadius = 0);
	//places a fuelled, repaired vehicle of the profile base clear of the player's front,
	//returns the new refID or 0 with *failure naming the refusal
	UInt32 Deliver(UInt32 baseFormID, const char** failure);
}
