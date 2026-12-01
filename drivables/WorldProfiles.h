#pragma once

class TESForm;

//per-worldspace traffic, DrivablesTraffic.ini [World.<worldspace editor id or hex form id>]. sRiders replaces the rider
//pool of ambient encounters there, sRideShares replaces [Traffic] sRideShares there
namespace Drivables::WorldProfiles {
	void ReadSettings(const char* path);
	//follows the player's worldspace and hands that world's ride shares to RideShares
	void Update();
	//a rider base, npc or leveled list, from the current world's sRiders, null when the world names none
	TESForm* PickRider();
	//share of the tank a census faction ride starts with in the current world, drawn from fFactionFuelMin to
	//fFactionFuelMax, below 0 when the world sets none
	float FactionFuelShare();
}
