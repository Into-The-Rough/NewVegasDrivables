#pragma once
#include "HorseAffinityDisplay.h"
#include "VehicleInspectionSummary.h"
#include "HorseCompanionDisplay.h"
#include "MountNoun.h"

namespace Drivables::HorseCommandMenu
{
	enum Action : UInt8
	{
		kActionNone,
		kActionRide,
		kActionFollow,
		kActionWait,
		kActionMakeActive,
		kActionUntether,
		kActionFeed,
		kActionInventory,
		kActionPet,
		kActionStimpak,
		kActionClaim,
		kActionRename,
		kActionLead,
		kActionReleaseLead,
		kActionDismount,
		kActionHitch,
		kActionVehicleClose,
		kActionDrive,
		kActionRepair,
		kActionRefuel,
		kActionStorage,
		kActionRestore,
		kActionOpenMenu,
		kActionRamp,
		kActionWash,
		kActionUnhitch,
	};

	struct View
	{
		UInt32 refID = 0;
		char name[64] = {};
		bool vehicle = false;
		bool inspectionGuide = false;
		VehicleInspectionSummary::View inspection = {};
		bool active = false;
		bool stabled = true;
		bool stolen = false;
		bool requiresTheft = false;
		bool canClaim = false;
		bool awaitsName = false;
		bool leading = false;
		bool canLead = false;
		bool mounted = false;
		bool wellRested = false;
		bool canHitch = false;
		char leadContext[160] = {};
		char feedContext[160] = {};
		char inventoryContext[160] = {};
		char stimpakContext[160] = {};
		bool following = false;
		bool waiting = false;
		bool tethered = false;
		bool canPet = false;
		//the mount has the clips to be petted or patted, the care slot is shown only then
		bool care = true;
		//the mount has the rein nodes for a lead rope, the lead slot is shown only then
		bool lead = true;
		//the mount builds a bond, its affinity line is shown only then
		bool bond = true;
		char noun[24] = "horse";
		bool brushing = false;
		char petContext[160] = {};
		char traits[128] = {};
		HorseAffinity::Display affinity;
		HorseCompanionDisplay::View companion;
		bool canFeed = false;
		bool canInventory = false;
		bool staminaEnabled = false;
		SInt32 feedCount = 0;
		float health = 0;
		float maximumHealth = 0;
		float staminaFraction = 1;
		bool canDrive = false;
		bool canRepair = false;
		bool canRefuel = false;
		bool storageAvailable = false;
		bool restoreAvailable = false;
		bool rampAvailable = false, rampOpen = false;
		bool trailerHitched = false;
		bool washAvailable = false, canWash = false;
		bool canRestore = false;
		bool fuelAvailable = false;
		bool fuelCells = false;
		bool reactorCoolant = false;
		bool flamerFuel = false;
		float fuelGallons = 0;
		float fuelCapacityGallons = 0;
		char driveLabel[24] = "Drive";
		char driveContext[160] = {};
		char repairContext[160] = {};
		char refuelContext[160] = {};
		char storageContext[160] = {};
		char restoreContext[160] = {};
		bool restoreWithoutPart = false;
		bool canStimpak = false;
		bool needsStimpak = false;
		SInt32 stimpakCount = 0;
		char lame[96] = {};
	};

	void InitHooks();
	bool Available();
	bool IsOpen();
	bool Show(const View& view);
	bool TakeAction(Action& action, UInt32& refID);
	bool PendingActionFor(UInt32 refID);
	void Reset();
}
