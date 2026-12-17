#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameExtraData.h"
#include "VehicleServiceSnapshot.h"
#include "VehicleServiceAccess.h"
#include "VehicleServiceQuery.h"
#include "VehicleRepairTools.h"
#include "VehicleProfiles.h"
#include "VehiclePersistence.h"
#include "VehicleAccess.h"
#include "WorldDistribution.h"
#include "WorldDistributionPolicy.h"
#include "EngineDemandAccess.h"
#include "SceneApi.h"
#include "DoorDamageRuntime.h"
#include "Boots.h"
#include "GlassDamageRuntime.h"
#include "HeadlightRuntime.h"
#include "HoodDamageRuntime.h"
#include "OneBody.h"
#include "FormName.h"
#include <cfloat>
#include <cmath>

namespace Drivables
{
	VehicleServicePolicy::VehicleClass VehicleClassFor(const Config& config)
	{
		char verb[16] = {};
		VehicleServicePolicy::BuildActionVerb(verb, sizeof(verb), config.promptText);
		if ((config.hoverRigidFlight || config.fixedWing) && !_stricmp(verb, "Fly"))
			return VehicleServicePolicy::kAircraft;
		if (config.hoverBike) return VehicleServicePolicy::kHoverVehicle;
		if (IsPedalBike(config)) return VehicleServicePolicy::kHumanPoweredRide;
		if (config.motorcycle) return VehicleServicePolicy::kMotorcycle;
		return VehicleServicePolicy::kRoadVehicle;
	}

	static bool CargoWeight(TESObjectREFR* vehicle, float& weight, bool refresh)
	{
		if (!vehicle) return false;
		//0x4bf220 creates inventory changes when absent; the sdk list getter does not
		ExtraContainerChanges::Data* changes =
			((ExtraContainerChanges::Data*(__cdecl*)(TESObjectREFR*))
				kAddr_GetInvChanges)(vehicle);
		if (!changes) return false;
		double value = !refresh && changes->totalWgCurrent >= 0 ? changes->totalWgCurrent : changes->GetInventoryWeight();
		if (!std::isfinite(value) || value < 0 || value > FLT_MAX) return false;
		weight = (float)value;
		return true;
	}

	bool VehicleCargoWeight(TESObjectREFR* vehicle, float& weight)
	{
		return CargoWeight(vehicle, weight, true);
	}

	bool SaddlebagWeight(TESObjectREFR* mount, float& weight)
	{
		//the actor inventory weight getter clamps non-player loads to carry capacity
		return CargoWeight(mount, weight, false);
	}

	VehicleServicePolicy::RefuelQuote BuildVehicleRefuelQuote(
		TESObjectREFR* vehicle, const Config& config)
	{
		if (!vehicle || !config.fuelOn) return VehicleServicePolicy::RefuelQuote();
		VehPersist& persist = Persist(vehicle->refID, config);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (config.flamerFuel) {
			TESForm* fuel = LookupForm(VehicleFuelPolicy::kFlamerFuel);
			TESForm* homemade = LookupForm(VehicleFuelPolicy::kHomemadeFlamerFuel);
			return VehicleFuelPolicy::BuildFlamerQuote(persist.fuel, config.fuelCap,
				RefItemCount(vehicle, fuel), RefItemCount(vehicle, homemade),
				RefItemCount(player, fuel), RefItemCount(player, homemade));
		}
		if (config.fuelCells) {
			TESForm* energy = LookupForm(VehicleFuelPolicy::kEnergyCell);
			TESForm* microfusion = LookupForm(VehicleFuelPolicy::kMicrofusionCell);
			return VehicleFuelPolicy::BuildChargeQuote(persist.fuel, config.fuelCap,
				RefItemCount(vehicle, energy), RefItemCount(vehicle, microfusion),
				RefItemCount(player, energy), RefItemCount(player, microfusion));
		}
		TESForm* can = LookupForm(SharedVehicleForm(config.reactorCoolant
			? VehicleFuelPolicy::kReactorCoolantLocal : VehicleFuelPolicy::kJerryCanLocal));
		auto quote = VehicleServicePolicy::BuildRefuelQuote(persist.fuel, config.fuelCap,
			RefItemCount(vehicle, can), RefItemCount(player, can), config.reactorCoolant != 0);
		quote.item = can ? can->refID : 0;
		return quote;
	}

	bool BuildVehicleServiceSnapshot(TESObjectREFR* vehicle, const Config& config,
		VehicleServicePolicy::ServiceSnapshot& output)
	{
		auto query = VehicleServiceQuery::Capture(vehicle);
		VehicleServicePolicy::ServiceSnapshot snapshot;
		const char* name = VehicleServicePolicy::ConfiguredVehicleName(config.promptText);
		if ((!name || !name[0]) && vehicle && vehicle->baseForm) name = FormFullName(vehicle->baseForm);
		if ((!name || !name[0]) && vehicle) name = vehicle->GetName();
		strncpy_s(snapshot.name, name && name[0] ? name : "Vehicle", _TRUNCATE);
		if (const char* fault = VehicleAccess::Fault(vehicle->refID))
			strncpy_s(snapshot.fault, fault, _TRUNCATE);
		else if (IsVehicleLocked(vehicle->refID)) strcpy_s(snapshot.fault, "Locked");
		UInt32 requiredRepair = 0;
		UInt32 partID = VehicleAccess::RestorationPart(vehicle->refID, requiredRepair);
		TESForm* part = partID ? LookupForm(partID) : nullptr;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (part && part->typeID == kFormType_TESObjectMISC && player) {
			bool repairMet = player->avOwner.GetActorValue(kAVCode_Repair) >= requiredRepair;
			UInt32 count = WorldDistribution::RestorationCount(vehicle->refID, partID);
			SInt32 heldCount = RefItemCount(player, part);
			UInt32 held = heldCount > 0 ? (UInt32)heldCount : 0;
			bool partMet = held >= count;
			snapshot.canRestore = !IsVehicleLocked(vehicle->refID) && repairMet && partMet;
			snapshot.restorationPart = partID;
			snapshot.restorationRepair = requiredRepair;
			snapshot.restorationCount = count;
			const char* partName = FormFullName(part);
			snprintf(snapshot.restoration, sizeof(snapshot.restoration),
				"%.60s: %u/%u (consumed)%s\nRepair %u: %s",
				partName && partName[0] ? partName : "Component",
				held, count, partMet ? "" : " (missing)",
				requiredRepair, repairMet ? "met" : "too low");
		}
		if (UInt32 skillOnly = WorldDistribution::RepairRequirement(vehicle->refID)) {
			snapshot.canRestore = player && !IsVehicleLocked(vehicle->refID)
				&& WorldDistributionPolicy::CanRepair(skillOnly, player->avOwner.GetActorValue(kAVCode_Repair));
			snapshot.restorationRepair = skillOnly;
			snprintf(snapshot.restoration, sizeof(snapshot.restoration), "Repair %u%s",
				skillOnly, snapshot.canRestore ? "" : " (requirements not met)");
		}
		snapshot.vehicleClass = VehicleClassFor(config);
		snapshot.visualFamily =
			VehicleServicePolicy::VisualFamilyForStyle(config.hudStyle);
		//a car with a boot lid is loaded at the lid
		snapshot.storageAvailable = HasVehicleStorage(config) && Boots::LidState(vehicle) == Boots::Lid::None;
		snapshot.cargoLimit = config.cargoLimit;
		if (snapshot.storageAvailable) {
			snapshot.cargoWeightAvailable = VehicleCargoWeight(vehicle,
				snapshot.cargoWeight);
			//inventory weight can dispatch itr perk callbacks before returning
			if (!VehicleServiceQuery::Current(query)) return false;
		}
		float baseHealth = VehicleBaseHealth(vehicle);
		float currentHealth = VehicleCurrentHealth(vehicle);
		snapshot.conditionPercent = VehicleServicePolicy::ConditionPercent(
			currentHealth, baseHealth);
		snapshot.maxHealth = baseHealth;
		snapshot.missingHealth = fmaxf(baseHealth - currentHealth, 0);
		player = PlayerCharacter::GetSingleton();
		snapshot.repairSkill = player ? player->avOwner.GetActorValue(kAVCode_Repair) : 0;
		VehicleRepairTools::Count(vehicle, config, snapshot.cargoTools, snapshot.playerTools);
		VehicleServicePolicy::RefuelQuote refuel =
			BuildVehicleRefuelQuote(vehicle, config);
		if (refuel.systemAvailable) {
			snapshot.fuelAvailable = true;
			snapshot.fuelCells = refuel.cells;
			snapshot.reactorCoolant = refuel.coolant;
			snapshot.flamerFuel = refuel.flamer;
			snapshot.fuelGallons = refuel.currentLitres / 3.785f;
			snapshot.fuelCapacityGallons = refuel.capacityLitres / 3.785f;
			snapshot.refuelState = refuel.tankFull
				? VehicleServicePolicy::kTankFull
				: VehicleServicePolicy::CanRefuel(refuel)
					? VehicleServicePolicy::kRefuelReady
					: VehicleServicePolicy::kNoJerryCan;
		}
		if (config.tyrePop && UsesTyreContact(config))
			snapshot.tyreLayout = config.bicycle || config.motorcycle
				? VehicleServicePolicy::kTwoTyres
				: VehicleServicePolicy::kFourTyres;
		snapshot.flatTyres = VehicleTyreMask(vehicle->refID);
		snapshot.missingDoors = MissingDoorMask(vehicle->refID);
		snapshot.glassShattered = VehicleGlassState(vehicle->refID) != 0;
		snapshot.deadLamps = LampMaskFor(vehicle->refID) & 3;
		snapshot.hoodState = VehicleHoodState(vehicle->refID);
		snapshot.bootState = Boots::DamageState(vehicle->refID);
		snapshot.gunConfigured = config.weaponLow != 0;
		snapshot.missilesConfigured = config.missileLow != 0;
		VehPersist& persist = Persist(vehicle->refID, config);
		snapshot.equipmentUnlocked = persist.tier >= config.weaponTier;
		output = snapshot;
		return true;
	}

	TESObjectREFR* ResolveVehicleServiceRef(UInt32 refID, Config*& config)
	{
		config = nullptr;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!refID || !player || player->GetDead() || !player->parentCell) return nullptr;
		TESForm* form = LookupForm(refID);
		TESObjectREFR* vehicle = form && (form->IsActor()
			|| form->typeID == kFormType_TESObjectREFR) ? (TESObjectREFR*)form : nullptr;
		if (!vehicle || !vehicle->parentCell || vehicle->GetDisabled()) return nullptr;
		Actor* actor = vehicle->IsActor() ? (Actor*)vehicle : nullptr;
		if ((actor && actor->GetDead()) || (!actor && !OneBody::IsHull(refID))
			|| VehicleCurrentHealth(vehicle) <= 0 || ServiceVehicleOccupied(refID)) return nullptr;
		config = ProfileForVehicle(vehicle);
		return config ? vehicle : nullptr;
	}
}
