#pragma once
#include "VehicleServiceSnapshot.h"
#include "VehicleServiceTransactions.h"
#include "VehicleInteraction.h"

namespace Drivables
{
	constexpr UInt32 kAddr_GetInvChanges = 0x4BF220;		//cdecl TESObjectREFR::GetInventoryChanges(ref)
	struct Config;
	bool ServiceVehicleOccupied(UInt32 refID);
	bool ServiceContextMatches(TESObjectREFR* vehicle);
	bool ServiceContextMatches(TESObjectREFR* vehicle, UInt32 playerCellID, UInt32 vehicleCellID);
	UInt8 VehicleTyreMask(UInt32 refID);
	void ServiceBeginMount(TESObjectREFR* vehicle);
	void ServiceSetFuel(UInt32 refID, const Config& config, float fuel);
	bool MountWaterBlocked(TESObjectREFR* vehicle, const Config& config, Actor* rider);
	UInt32 SiblingFormID(TESObjectREFR* vehicle, UInt32 lowID);
	void CornerMessage(const char* message);
}
