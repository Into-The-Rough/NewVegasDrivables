#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameUI.h"
#include "nvse/PluginAPI.h"
#include "WorldDistribution.h"
#include "WorldDistributionPolicy.h"
#include "WorldVehicleRecovery.h"
#include "BuriedHighwayman.h"
#include "CoveredVehicle.h"
#include "PrimmDeathCar.h"
#include "AlienRecovery.h"
#include "OwbHoverBike.h"
#include "CrashSite.h"
#include "HorseOwnershipPolicy.h"
#include "HorseOwnership.h"
#include "HorseLead.h"
#include "HorseTethers.h"
#include "CowboyLasso.h"
#include "VehicleAccess.h"
#include "VehicleGarage.h"
#include "CarriedBoard.h"
#include "VehicleAwards.h"
#include "VehiclePersistence.h"
#include "VehicleProfiles.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "OneBody.h"
#include "VehicleServiceAccess.h"
#include "VehicleServicePolicy.h"
#include "Log.h"
#include <cstring>


namespace Drivables::WorldDistribution
{
	using namespace WorldDistributionPolicy;
	static UInt32 s_prefix;
	static bool s_alienEnabled;
	static bool s_highwaymanEnabled, s_deathCarEnabled;
	static bool s_coveredEnabled[kCount];
	static TESQuest* s_volare;
	static bool s_b29Deferred;
	static bool s_hoverRetry;
	static float s_hoverWait;
	static UInt32 s_generation;
	static UInt32 s_switches, s_beforeSwitches;
	static bool s_bound, s_loading, s_updating;
	static UInt8 s_state[kCount], s_before[kCount];
	static std::uint64_t s_applied;
	static bool s_appliedValid;
	static bool s_recoveryPending = true;
	static bool s_wreckHidden;
	static float s_recoveryWait;
	static HorseOwnershipPolicy::LoadState s_load;
	static const char kFleaFault[] = "Engine damaged. Repair 40 required.";
	static const char kPatrolFault[] = "Ignition damaged. Repair 75 required.";
	static const struct Restoration {
		unsigned placement, repair;
		const char* fault;
		UInt32 part = 0;
		bool ownPart = false;
		unsigned count = 1;
	} kRestorations[] = {
		{kMarineAPC, 100, "Engine seized. Repair 100 and two Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true, 2},
		{kMotorChariot, 50, "Engine damaged. Repair 50 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true},
		{kAlien, 100, "Flight controls damaged. Repair 100 and two Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true, 2},
		{kMotorbike, 100, "Engine seized. Repair 100 required."},
		{kFusionFlea, 40, kFleaFault},
		{kOldRustyCar, 75, "Engine seized. Repair 75 required."},
		{kPatrolCar, 75, kPatrolFault},
		{kHighwayPatrolCar, 75, kPatrolFault},
		{kVertibird, 100, "Flight controls damaged. Repair 100 and a sensor module required.", 0x22109},
		{kCorvega, 75, "Engine seized. Repair 75 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true},
		{kCommonwealth, 100, "Engine seized. Repair 100 and two Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true, 2},
		{kPershing, 100, "Engine seized. Repair 100 and two Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true, 2},
		{kDeSoto, 50, "Engine damaged. Repair 50 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true},
		{kType736, 50, "Engine damaged. Repair 50 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true},
		{kHighwayman, 100, "Engine seized. Repair 100 and two Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true, 2},
		{kTruckJunction, 50, "Engine damaged. Repair 50 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true},
		{kTruckPowder, 50, "Engine damaged. Repair 50 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true},
		{kTruckArmySearchlightA, 50, "Engine damaged. Repair 50 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true},
		{kTruckArmySearchlightB, 50, "Engine damaged. Repair 50 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true},
		{kTruckArmySearchlightC, 50, "Engine damaged. Repair 50 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true},
		{kTruckFireSearchlightA, 50, "Engine damaged. Repair 50 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true},
		{kTruckFireSearchlightB, 50, "Engine damaged. Repair 50 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true},
		{kDeathCar, 75, "Engine seized. Repair 75 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true},
		{kInterceptor, 75, "Engine seized. Repair 75 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true},
		{kHotrod, 75, "Engine unfinished. Repair 75 and Car Repair Tools required.",
			VehicleServicePolicy::kCarRepairToolsLocal, true}};

	void Bind(UInt8 modIndex)
	{
		BuriedHighwayman::Bind(modIndex);
		CoveredVehicle::Bind(modIndex);
		PrimmDeathCar::Bind(modIndex);
		AlienRecovery::Bind(modIndex);
		s_alienEnabled = false;
		s_deathCarEnabled = false;
		memset(s_coveredEnabled, 0, sizeof(s_coveredEnabled));
		OwbHoverBike::Bind();
		++s_generation;
		s_bound = modIndex != 0xFF;
		s_prefix = UInt32(modIndex) << 24;
		//esm quest forms live for the data handler lifetime; save loads replace their flags in place
		TESForm* quest = s_bound ? LookupForm(0xFF5DF) : nullptr;
		s_volare = quest && quest->typeID == kFormType_TESQuest ? (TESQuest*)quest : nullptr;
		s_b29Deferred = false;
		if (s_bound && !s_volare) Log("distribution: Volare! quest unavailable; B-29 remains gated");
		s_appliedValid = false;
	}

	static TESObjectREFR* Resolve(UInt32 id)
	{
		TESForm* form = LookupForm(id);
		if (!form || !form->GetIsReference()) return nullptr;
		auto ref = (TESObjectREFR*)form;
		return ref->IsDeleted() ? nullptr : ref;
	}

	UInt32 PlacedRefForBase(UInt32 baseFormID)
	{
		if (!s_prefix || !baseFormID) return 0;
		for (unsigned i = 0; i < kCount; i++) {
			if (s_state[i] & kScrapped) continue;
			TESObjectREFR* ref = Resolve(s_prefix | kVehicleIDs[i]);
			if (ref && ref->baseForm && ref->baseForm->refID == baseFormID) return ref->refID;
		}
		return 0;
	}

	void Claim(UInt32 refID)
	{
		if (!s_bound || s_loading || s_updating) return;
		for (unsigned i = 0; i < kMountCount; ++i) {
			if (refID != (s_prefix | kMounts[i].ref)) continue;
			UInt32 bit = 1u << (kMountStart + i);
			s_switches = (s_switches & ~bit) | (bit << kClaimShift);
			return;
		}
		for (unsigned i = 0; i < kCount; ++i) {
			if (refID != (s_prefix | kVehicleIDs[i]) || !(s_state[i] & kInitialized)
				|| (s_state[i] & kClaimed)) continue;
			s_state[i] |= kClaimed;
			s_appliedValid = false;
			Log("distribution: claimed %08X", refID);
		}
	}

	void Scrap(UInt32 refID)
	{
		if (!s_bound || s_loading) return;
		for (unsigned i = 0; i < kCount; ++i) {
			if (refID != (s_prefix | kVehicleIDs[i])) continue;
			s_state[i] |= kInitialized | kClaimed | kScrapped;
			if (i == kFusionFlea) s_switches &= ~(1u << kFleaBit);
			s_appliedValid = false;
			Log("distribution: scrapped %08X", refID);
			return;
		}
	}

	UInt32 RepairRequirement(UInt32 refID)
	{
		if (!s_bound) return 0;
		for (const auto& entry : kRestorations) {
			if (entry.part || refID != (s_prefix | kVehicleIDs[entry.placement])
				|| !(s_state[entry.placement] & kInitialized)) continue;
			const char* fault = VehicleAccess::Fault(refID);
			return fault && !strcmp(fault, entry.fault) ? entry.repair : 0;
		}
		return 0;
	}

	UInt32 RestorationCount(UInt32 refID, UInt32 partID)
	{
		if (s_bound) for (const auto& entry : kRestorations) {
			if (entry.part && refID == (s_prefix | kVehicleIDs[entry.placement])
				&& partID == (entry.ownPart ? s_prefix | entry.part : entry.part)) return entry.count;
		}
		return 1;
	}

	bool HighwaymanRepairAvailable(UInt32 refID)
	{
		return s_bound && !s_loading && s_highwaymanEnabled
			&& refID == (s_prefix | kVehicleIDs[kHighwayman])
			&& (s_state[kHighwayman] & kInitialized) && !(s_state[kHighwayman] & (kRecovered | kScrapped))
			&& VehicleAccess::Fault(refID);
	}

	bool FinishHighwaymanRepair(UInt32 refID)
	{
		if (!HighwaymanRepairAvailable(refID)) return false;
		TESObjectREFR* car = Resolve(refID);
		if (!WorldVehicleRecovery::RecoverHighwayman(car, true)
			|| !VehicleAccess::SetFault(refID, "")) return false;
		s_state[kHighwayman] |= kClaimed | kRecovered;
		s_appliedValid = false;
		return true;
	}

	static void SetParent(TESObjectREFR* parent, bool enabled, bool force = false)
	{
		//native queues propagate enable parents; the sdk has no matching primitive
		if (!force && parent->GetDisabled() != enabled) return;
		UInt32 id = parent->refID, generation = s_generation;
		CdeclCall<void>(0x5AA5D0, parent);
		if (generation != s_generation || Resolve(id) != parent) return;
		if (enabled) CdeclCall<void>(0x5AA580, parent);
		else CdeclCall<void>(0x5AA500, parent, false);
		Log("distribution: parent %08X %s", id, enabled ? "enabled" : "disabled");
	}

	static void SwitchRef(TESObjectREFR* ref, UInt32 bit, bool enable)
	{
		if (enable && !(s_switches & bit)) return;
		if (!enable && ref->GetDisabled()) return;
		if (enable) s_switches &= ~bit;
		else s_switches |= bit;
		SetParent(ref, enable);
	}

	static void LoosePlacements(const Config& config)
	{
		UInt32 generation = s_generation;
		for (unsigned i = 0; i < kFleaBit; ++i) {
			if (generation != s_generation) return;
			bool mount = i >= kMountStart;
			const Placement& item = mount ? kMounts[i - kMountStart] : kPickups[i];
			UInt32 bit = 1u << i;
			if (s_switches & (bit << kClaimShift)) continue;
			UInt32 id = s_prefix | item.ref;
			auto* ref = Resolve(id);
			if (!ref || ref->refID != id || ref->IsTaken() || !ref->baseForm || ref->baseForm->refID != (s_prefix | item.base)) continue;
			if (mount) {
				if (ref->typeID != kFormType_Creature || ref->baseForm->typeID != kFormType_TESCreature) continue;
				if (static_cast<Actor*>(ref)->GetDead() || VehicleAccess::IsRetained(id) || VehicleBusy(id)
					|| HorseOwnership::IsStabled(id) || HorseOwnership::IsOwned(ref) || HorseLead::Active(id)
					|| HorseTethers::Contains(id) || CowboyLasso::OwnsHorseMovement(id) || CowboyLasso::HorseHasStowedCaptive(id)) {
					s_switches = (s_switches & ~bit) | (bit << kClaimShift);
					continue;
				}
			} else if (ref->typeID != kFormType_TESObjectREFR
				|| ref->baseForm->typeID != (item.base == 0xE77 ? kFormType_TESObjectARMO : kFormType_TESObjectMISC)) continue;
			SwitchRef(ref, bit, config.worldPlacements || (mount && config.worldMountsOnly));
		}
	}

	static unsigned CoveredIndex(UInt32 refID)
	{
		for (unsigned i = 0; i < kCount; ++i)
			if (CoverParent(i) && refID == (s_prefix | kVehicleIDs[i])) return i;
		return kCount;
	}

	bool CoveredRepairAvailable(UInt32 refID)
	{
		unsigned i = CoveredIndex(refID);
		return i < kCount && s_bound && !s_loading && !s_updating
			&& s_coveredEnabled[i]
			&& refID == (s_prefix | kVehicleIDs[i]) && (s_state[i] & kInitialized)
			&& !(s_state[i] & (kRecovered | kScrapped)) && VehicleAccess::Fault(refID);
	}

	bool FinishCoveredRepair(UInt32 refID)
	{
		if (!CoveredRepairAvailable(refID) || !VehicleAccess::SetFault(refID, "")) return false;
		unsigned i = CoveredIndex(refID);
		s_state[i] |= kClaimed | kRecovered;
		s_appliedValid = false;
		return true;
	}

	bool DeathCarRepairAvailable(UInt32 refID)
	{
		return s_bound && !s_loading && !s_updating && s_deathCarEnabled
			&& refID == (s_prefix | kVehicleIDs[kDeathCar]) && (s_state[kDeathCar] & kInitialized)
			&& !(s_state[kDeathCar] & (kRecovered | kScrapped)) && VehicleAccess::Fault(refID);
	}

	bool FinishDeathCarRepair(UInt32 refID)
	{
		if (!DeathCarRepairAvailable(refID) || !VehicleAccess::SetFault(refID, "")) return false;
		s_state[kDeathCar] |= kClaimed | kRecovered;
		s_appliedValid = false;
		return true;
	}

	bool AlienRecovered()
	{
		return s_bound && !s_loading && (s_state[kAlien] & kRecovered);
	}

	bool AlienRepairAvailable(UInt32 refID)
	{
		return s_bound && !s_loading && !s_updating && s_alienEnabled
			&& refID == (s_prefix | kVehicleIDs[kAlien]) && (s_state[kAlien] & kInitialized)
			&& !(s_state[kAlien] & (kRecovered | kScrapped)) && VehicleAccess::Fault(refID);
	}

	bool FinishAlienRepair(UInt32 refID)
	{
		if (!AlienRepairAvailable(refID) || !Resolve(AlienRecovery::kShip) || !VehicleAccess::SetFault(refID, "")) return false;
		s_state[kAlien] |= kClaimed | kRecovered;
		s_appliedValid = false;
		return true;
	}

	bool RecoverRestored(UInt32 refID, bool commit)
	{
		if (!s_bound) return true;
		if (refID == (s_prefix | kVehicleIDs[kAlien])) return AlienRecovered();
		//the buried car can only be restored through its wreck, never the hidden vehicle menu
		if (refID == (s_prefix | kVehicleIDs[kHighwayman]))
			return !s_loading && (s_state[kHighwayman] & kRecovered);
		unsigned covered = CoveredIndex(refID);
		if (covered < kCount) return !s_loading && (s_state[covered] & kRecovered);
		if (refID == (s_prefix | kVehicleIDs[kDeathCar]))
			return !s_loading && (s_state[kDeathCar] & kRecovered);
		if (refID != (s_prefix | kVehicleIDs[kVertibird])) return true;
		if (s_loading || !(s_state[kVertibird] & kInitialized) || (s_state[kVertibird] & kScrapped)) return false;
		if (s_state[kVertibird] & kRecovered) return true;
		TESObjectREFR* vehicle = Resolve(refID);
		if (!vehicle || vehicle->GetDisabled() || !vehicle->GetRefNiNode()
			|| VehicleBusy(refID)) return false;
		//the sdk declares GetParentWorld in its unlinked gameobjects translation unit
		TESWorldSpace* world = ThisCall<TESWorldSpace*>(0x575D70, vehicle);
		if (!world) return false;
		constexpr UInt32 kWastelandWorld = 0xDA726;
		bool atSite = world->refID == kWastelandWorld
			&& AtVertibirdCrash(vehicle->position.x, vehicle->position.y, vehicle->position.z);
		bool onPad = false;
		if (atSite && !CrashSite::Recover(vehicle, commit, &onPad)) return false;
		if (commit) {
			s_state[kVertibird] |= kClaimed | kRecovered;
			s_appliedValid = false;
			s_recoveryPending = false;
			if (atSite) CornerMessage(onPad ? "Vertibird recovered onto clear ground northeast of the wreck."
											: "Vertibird recovered onto clear ground near the wreck.");
		}
		return true;
	}

	void UpdateRecovery(float dt)
	{
		BuriedHighwayman::Update();
		CoveredVehicle::Update(dt);
		PrimmDeathCar::Update(dt);
		AlienRecovery::Update(dt);
		if (s_bound && !s_loading && s_appliedValid && (s_state[kVertibird] & kInitialized)) {
			TESObjectREFR* wreck = Resolve(kCrashWreck);
			TESObjectREFR* parent = wreck ? Resolve(s_prefix | kParentIDs[kVertibird]) : nullptr;
			//a record another plugin won has no link to the aircraft's parent: the scenery is hidden here, and only what was hidden here is shown again
			if (parent && !wreck->extraDataList.GetByType(kXData_ExtraEnableStateParent)) {
				if (!parent->GetDisabled()) {
					s_wreckHidden |= !wreck->GetDisabled();
					SetParent(wreck, false);
				} else if (s_wreckHidden) {
					SetParent(wreck, true);
					s_wreckHidden = false;
				}
			}
			if (!(s_state[kVertibird] & (kRecovered | kScrapped)))
				CrashSite::Update(Resolve(s_prefix | kVehicleIDs[kVertibird]), wreck, dt);
		}
		if (s_hoverRetry && !s_loading) {
			s_hoverWait -= dt;
			if (s_hoverWait <= 0) { s_appliedValid = false; s_hoverWait = 1.0f; }
		}
		if (!s_recoveryPending || !s_bound || s_loading
			|| !(s_state[kVertibird] & kInitialized)) return;
		if (s_state[kVertibird] & (kRecovered | kScrapped)) {
			s_recoveryPending = false;
			return;
		}
		s_recoveryWait -= dt;
		if (s_recoveryWait > 0) return;
		s_recoveryWait = 1.0f;
		UInt32 id = s_prefix | kVehicleIDs[kVertibird];
		//fresh wrecks recover through restoration; old repaired saves retry when their scene loads
		if (VehicleAccess::Fault(id)) { s_recoveryPending = false; return; }
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!player || !player->parentCell || !ui || ui->currentMode != 1) return;
		RecoverRestored(id, true);
	}

	void Update(const Config& config)
	{
		if (!s_bound || s_loading || s_updating) return;
		s_highwaymanEnabled = config.worldPlacements && config.worldHighwayman;
		s_deathCarEnabled = config.worldPlacements && config.worldDeathCar;
		s_alienEnabled = config.worldPlacements && config.worldAlienCraft;
		//GetQuestCompleted (0x59E400) tests questFlags bit 2; failed endings must stay locked
		bool volareComplete = s_volare && (s_volare->questFlags
			& (TESQuest::kFlag_Completed | TESQuest::kFlag_Failed)) == TESQuest::kFlag_Completed;
		bool owbComplete = OwbHoverBike::Completed();
		std::uint64_t desired = (config.worldPlacements ? 1u : 0u)
			| (config.worldBicycle ? 2u : 0u) | (config.worldMotorbike ? 4u : 0u)
			| (config.worldPlane ? 8u : 0u)
			| (config.worldSkateboardNorth ? 16u : 0u) | (config.worldSkateboardEast ? 32u : 0u)
			| (config.worldSkateboardNellis ? 64u : 0u) | (config.worldPogo ? 128u : 0u)
			| (config.worldUnicycle ? 256u : 0u)
			| (config.worldOldRustyCar ? 512u : 0u) | (config.worldPatrolCar ? 1024u : 0u)
			| (config.worldWheelchairClinic ? 2048u : 0u)
			| (config.worldWheelchairMcCarran ? 4096u : 0u) | (config.worldBicycleMcCarran ? 8192u : 0u)
			| (config.worldBoat ? 16384u : 0u) | (config.worldGolfCart ? 32768u : 0u)
			| (config.worldPatrolCarHighway ? 65536u : 0u)
			| (config.worldVertibird ? 131072u : 0u)
			| (config.worldCorvega ? 262144u : 0u)
			| (config.worldB29 ? 524288u : 0u)
			| (config.worldApocalypticBuggy ? 1048576u : 0u)
			| (config.worldType736 ? (2ull << kType736) : 0u)
			| (config.worldHighwayman ? (2ull << kHighwayman) : 0u)
			| (config.worldHopperVault21 ? (2ull << kHopperVault21) : 0u)
			| (config.worldHopperNovac ? (2ull << kHopperNovac) : 0u)
			| (config.worldHoverBike ? (2ull << kHoverBike) : 0u)
			| (config.worldHotrod ? (2ull << kHotrod) : 0u)
			| (config.worldTruckJunction ? (2ull << kTruckJunction) : 0u)
			| (config.worldTruckPowder ? (2ull << kTruckPowder) : 0u)
			| (config.worldArmyTrucks ? (2ull << kTruckArmySearchlightA) | (2ull << kTruckArmySearchlightB) | (2ull << kTruckArmySearchlightC) : 0u)
			| (config.worldFireTrucks ? (2ull << kTruckFireSearchlightA) | (2ull << kTruckFireSearchlightB) : 0u)
			| (config.worldDeathCar ? (2ull << kDeathCar) : 0u)
			| (config.worldInterceptor ? (2ull << kInterceptor) : 0u)
			| (config.worldDeSoto ? (2ull << kDeSoto) : 0u)
			| (config.worldPershing ? (2ull << kPershing) : 0u)
			| (config.worldAlienCraft ? (2ull << kAlien) : 0u)
			| (config.worldCommonwealthTank ? (2ull << kCommonwealth) : 0u)
			| (config.worldMarineAPC ? (2ull << kMarineAPC) : 0u)
			| (config.worldMotorChariot ? (2ull << kMotorChariot) : 0u)
			| (config.worldWoodenCart188 ? (2ull << kWoodenCart188) : 0u)
			| (config.worldWoodenCartGrub ? (2ull << kWoodenCartGrub) : 0u)
			| (config.worldTrailerForlornHope ? (2ull << kTrailerForlornHope) : 0u)
			| (config.worldTrailerCampGolf ? (2ull << kTrailerCampGolf) : 0u)
			| (volareComplete ? (2ull << kCount) : 0u)
			| (owbComplete ? (4ull << kCount) : 0u)
			| (config.worldKhanScramblers ? (2ull << kKhanLab) | (2ull << kKhanLonghouse) : 0u)
			| (config.worldFighterJet ? (2ull << kFighterJet) : 0u)
			| (config.worldHovercraft ? (2ull << kHovercraft) : 0u)
			| (config.worldTandem188 ? (2ull << kTandem188) : 0u)
			| (config.worldFusionFlea ? (2ull << kFusionFlea) : 0u)
			| (config.worldMountsOnly ? (8ull << kCount) : 0u);
		if (s_appliedValid && desired == s_applied && (!s_b29Deferred
			|| VehicleBusy(s_prefix | kVehicleIDs[kB29]))) return;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!player || !player->parentCell || !ui || ui->currentMode != 1) return;
		s_updating = true;
		UInt32 generation = s_generation;
		LoosePlacements(config);
		if (generation != s_generation) {
			s_updating = false;
			return;
		}
		bool awarded = false;
		s_hoverRetry = false;
		s_b29Deferred = false;
		bool complete = true;
		for (unsigned i = 0; i < kCount; ++i) {
			UInt32 id = s_prefix | kVehicleIDs[i];
			TESObjectREFR* vehicle = Resolve(id);
			if (i == kFusionFlea && (!vehicle || vehicle->refID != id || vehicle->IsTaken() || vehicle->typeID != kFormType_TESObjectREFR || !vehicle->baseForm || vehicle->baseForm->refID != (s_prefix | 0xE17) || vehicle->baseForm->typeID != kFormType_TESObjectCONT || VehicleWrecked(id))) continue;
			if (s_state[i] & kScrapped) {
				s_coveredEnabled[i] = false;
				bool inverse = ReplacesScenery(i);
				//0x5aa720 enables parents before draining disables, even an already hidden child needs its own disable
				if (vehicle) SetParent(vehicle, false, inverse);
				else complete = false;
				auto set = [&](UInt32 refID, bool enabled) {
					if (generation != s_generation) return;
					if (auto* ref = Resolve(refID)) SetParent(ref, enabled);
					else complete = false;
				};
				if (UInt32 cover = CoverParent(i)) set(s_prefix | cover, false);
				if (i == kAlien && (s_state[i] & kRecovered)) set(AlienRecovery::kShip, false);
				if (kParentIDs[i] != kVehicleIDs[i]) set(s_prefix | kParentIDs[i], inverse);
				if (generation != s_generation) {
					s_updating = false;
					return;
				}
				continue;
			}
			TESObjectREFR* parent = Resolve(s_prefix | kParentIDs[i]);
			if (!vehicle || !parent) {
				complete = false;
				continue;
			}
			bool khan = i == kKhanLab || i == kKhanLonghouse;
			const Config* profile = khan ? ProfileForVehicle(vehicle) : nullptr;
			float capacity = profile ? profile->fuelCap : 0;
			if (khan && (s_state[i] & kInitialized) && !(s_state[i] & kFuelSeeded)) {
				float fuel = VehicleFuel(id);
				if (!(fuel >= 0) || !(capacity > 0)
					|| (fuel == 0 && !SetVehicleFuel(id, capacity * .25f))) {
					complete = false;
					continue;
				}
				s_state[i] |= kFuelSeeded;
			}
			if (VehicleGarage::IsStored(id) || CarriedBoard::IsPacked(id)) continue;
			if (!(s_state[i] & kInitialized)) {
				bool existing = HasVehicleHistory(id) || VehicleAccess::IsRetained(id);
				if (!existing) {
					bool ready = true;
					for (const auto& entry : kRestorations) {
						if (i != entry.placement) continue;
						ready = VehicleAccess::SetFault(id, entry.fault);
						if (ready && entry.part)
							ready = VehicleAccess::SetRestoration(id,
								LookupForm(entry.ownPart ? s_prefix | entry.part : entry.part), entry.repair);
					}
					if (!ready) {
						complete = false;
						continue;
					}
					float fuel = khan ? capacity * .25f : 0;
					if ((khan && !(fuel > 0)) || (SeedsFuel(i) && !SetVehicleFuel(id, fuel))) {
						complete = false;
						continue;
					}
				}
				//seeding the flea's empty tank creates history even if nobody has touched it
				bool claimed = existing;
				if (existing && i == kFusionFlea && (s_switches & (1u << kFleaBit)) && VehicleFuel(id) == 0) {
					const char* fault = VehicleAccess::Fault(id);
					if (fault && !strcmp(fault, kFleaFault)) claimed = false;
				}
				s_state[i] = kInitialized | (claimed ? kClaimed : 0) | (khan ? kFuelSeeded : 0);
				Log("distribution: initialized %08X existing %u", id, existing);
			}
			if (i == kPatrolCar) {
				//older saves carry the repair 50 fault, already repaired engines are preserved
				const char* fault = VehicleAccess::Fault(id);
				if (fault && !strcmp(fault, "Ignition damaged. Repair 50 required."))
					if (!VehicleAccess::SetFault(id, kPatrolFault)) complete = false;
			}
			if ((i == kHighwayman || i == kDeathCar || CoverParent(i)) && !VehicleAccess::Fault(id))
				s_state[i] |= kClaimed | kRecovered;
			if ((i == kHoverBike || i == kAlien) && VehicleAccess::IsRetained(id)) s_state[i] |= kClaimed | kRecovered;
			bool busy = VehicleBusy(id);
			if (VehicleAccess::IsRetained(id) || busy) s_state[i] |= kClaimed;
			bool enabled = Enabled(s_state[i], config.worldPlacements || !Mastered(i), (desired & (2ull << i)) != 0);
			if (i == kHoverBike) {
				if (!(s_state[i] & kRecovered) && owbComplete && config.worldPlacements && config.worldHoverBike) {
					bool placed = OwbHoverBike::Place(id, s_prefix | kParentIDs[i]);
					if (generation != s_generation) { s_updating = false; return; }
					if (placed) {
						s_state[i] |= kClaimed | kRecovered;
						awarded = true;
						Log("distribution: Hover Bike reward placed %08X outside Think Tank", id);
					}
					else { s_hoverRetry = true; s_hoverWait = 1.0f; }
					parent = Resolve(s_prefix | kParentIDs[i]);
					if (!parent) { complete = false; continue; }
				}
				enabled = (s_state[i] & kRecovered) != 0;
			}
			if (UInt32 local = CoverParent(i)) {
				TESObjectREFR* coverParent = Resolve(s_prefix | local);
				bool restored = (s_state[i] & kRecovered) != 0;
				s_coveredEnabled[i] = enabled && coverParent;
				if (coverParent) SetParent(coverParent, enabled && !restored);
				else complete = false;
				enabled = enabled && restored;
			}
			if (i == kHighwayman || i == kDeathCar) enabled = (s_state[i] & kRecovered) != 0;
			if (i == kAlien) {
				enabled = (s_state[i] & kRecovered) != 0;
				//leave vanilla encounter selection untouched until the recovery commits
				if (enabled) {
					if (TESObjectREFR* ship = Resolve(AlienRecovery::kShip)) SetParent(ship, false);
					else complete = false;
				}
			}
			if (i == kB29 && !volareComplete) {
				//a save from before the volare gate may load with the player still in the bomber
				s_b29Deferred = busy;
				enabled = busy;
			}
			if (i == kFusionFlea) {
				if (s_state[i] & kClaimed) s_switches &= ~(1u << kFleaBit);
				else SwitchRef(parent, 1u << kFleaBit, enabled);
			} else SetParent(parent, enabled);
			if (generation != s_generation) {
				s_updating = false;
				return;
			}
			bool reward = enabled && ((i == kB29 && volareComplete) || (i == kHoverBike && (s_state[i] & kRecovered)) || (i == kAlien && (s_state[i] & kRecovered)));
			if (reward && !VehicleWrecked(id)) {
				bool granted = VehicleAccess::IsRetained(id) || VehicleAccess::GiveToPlayer(id);
				if (generation != s_generation) {
					s_updating = false;
					return;
				}
				if (granted) VehicleAwards::Notify(i == kB29 ? VehicleAwards::B29
						: i == kHoverBike                    ? VehicleAwards::HoverBike
															 : VehicleAwards::Alien);
			}
		}
		if (!complete) Log("distribution: missing placement/profile; retry on settings change or load");
		s_applied = desired;
		s_appliedValid = true;
		s_updating = false;
		if (awarded) CornerMessage("Hover Bike unlocked outside the Think Tank entrance. Bring Energy Cells or MFCs.");
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!s_bound || !ser->OpenRecord('DWPL', 38)) return;
		ser->WriteRecord32(kCount);
		for (unsigned i = 0; i < kCount; ++i) {
			ser->WriteRecord32(s_prefix | kVehicleIDs[i]);
			ser->WriteRecord8(s_state[i]);
		}
		ser->WriteRecord32(s_switches);
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		unsigned expected = version == 1 ? kLegacyCount : version == 2 ? kNoveltyCount
			: version == 3                                             ? kRoadCount
			: version == 4                                             ? kClinicCount
			: version == 5                                             ? kMcCarranCount
			: version == 6                                             ? kBoatCount
			: version == 7                                             ? kCampGolfCount
			: version == 8                                             ? kHighwayCount
			: version <= 10                                            ? kVertibirdCount
			: version == 11                                            ? kCorvegaCount
			: version == 12                                            ? kB29Count
			: version == 13                                            ? kApocalypticBuggyCount
			: version == 14                                            ? kType736Count
			: version == 15                                            ? kHighwaymanCount
			: version == 16                                            ? kHopperCount
			: version == 17                                            ? kHoverBikeCount
			: version <= 19                                            ? kHotrodCount
			: version == 20                                            ? kTruckCount
			: version == 21                                            ? kDeathCarCount
			: version == 22                                            ? kInterceptorCount
			: version == 23                                            ? kDeSotoCount
			: version == 24                                            ? kPershingCount
			: version == 25                                            ? kAlienCount
			: version == 26                                            ? kCommonwealthCount
			: version == 27                                            ? kMotorChariotCount
			: version == 28                                            ? kTrailerCount
			: version == 29                                            ? kArmyTruckCount
			: version == 30                                            ? kFireTruckCount
			: version <= 32                                            ? kKhanCount
			: version == 33                                            ? kFighterJetCount
			: version == 34                                            ? kHovercraftCount
			: version == 35                                            ? kTandemCount
																	   : kCount;
		//a rejected record leaves every placement unset, Update then sets each from the world as it stands
		auto reject = [&](const char* why) {
			Log("distribution: save record rejected, %s (version %u length %u), placements are set again from the world", why, version, length);
		};
		if (!s_load.ClaimRecord() || (version < 1 || version > 38) || length != 4 + 5 * expected + (version >= 37 ? 4 : 0)) {
			reject("unknown version or length");
			return;
		}
		UInt8 candidate[kCount] = {};
		std::uint64_t seen = 0;
		UInt32 count = ser->ReadRecord32();
		if (count != expected) {
			reject("wrong count");
			return;
		}
		for (unsigned row = 0; row < count; ++row) {
			UInt32 saved = ser->ReadRecord32(), resolved = 0;
			UInt8 state = ser->ReadRecord8();
			if (!Valid(state) || (version < 38 && (state & kScrapped)) || !ser->ResolveRefID(saved, &resolved)) {
				reject("unknown state or reference");
				return;
			}
			unsigned i = 0;
			while (i < expected && resolved != (s_prefix | kVehicleIDs[i])) ++i;
			if (i == expected || (seen & (1ull << i))) {
				reject("unknown or repeated placement");
				return;
			}
			if ((state & kFuelSeeded) && (version < 32 || (i != kKhanLab && i != kKhanLonghouse))) {
				reject("fuel flag on the wrong placement");
				return;
			}
			if ((state & kRecovered) && !((version >= 10 && i == kVertibird) || (version >= 15 && i == kHighwayman) || (version >= 17 && i == kHoverBike) || (version >= 19 && i == kHotrod) || (version >= 21 && i == kDeathCar) || (version >= 22 && i == kInterceptor) || (version >= 25 && i == kAlien) || (version >= 26 && (i == kPershing || i == kCommonwealth)) || (version >= 27 && i == kMarineAPC))) {
				reject("recovery flag on the wrong placement");
				return;
			}
			seen |= 1ull << i;
			candidate[i] = state;
		}
		UInt32 switches = version >= 37 ? ser->ReadRecord32() : 0;
		if (!ValidSwitches(switches)) {
			reject("invalid placement switches");
			return;
		}
		s_switches = switches;
		memcpy(s_state, candidate, sizeof(s_state));
		Log("distribution: loaded %u placements", count);
	}

	void PrepareLoad()
	{
		BuriedHighwayman::Reset();
		CoveredVehicle::Reset();
		PrimmDeathCar::Reset();
		AlienRecovery::Reset();
		s_alienEnabled = false;
		OwbHoverBike::Reset();
		CrashSite::Reset();
		s_wreckHidden = false;
		++s_generation;
		s_hoverRetry = false;
		s_highwaymanEnabled = s_deathCarEnabled = false;
		memset(s_coveredEnabled, 0, sizeof(s_coveredEnabled));
		s_load.CallbackStarted();
		memset(s_state, 0, sizeof(s_state));
		//the world switch can leave unclaimed placements disabled even when dwpl is lost
		s_switches = kHiddenMask;
		s_appliedValid = false;
	}

	void OnWorldReset(bool loadingSave)
	{
		BuriedHighwayman::Reset();
		CoveredVehicle::Reset();
		PrimmDeathCar::Reset();
		AlienRecovery::Reset();
		s_alienEnabled = false;
		OwbHoverBike::Reset();
		CrashSite::Reset();
		s_wreckHidden = false;
		++s_generation;
		s_hoverRetry = false;
		s_highwaymanEnabled = s_deathCarEnabled = false;
		memset(s_coveredEnabled, 0, sizeof(s_coveredEnabled));
		s_recoveryPending = true;
		s_recoveryWait = 0;
		s_loading = loadingSave;
		s_appliedValid = false;
		if (loadingSave) {
			memcpy(s_before, s_state, sizeof(s_state));
			s_beforeSwitches = s_switches;
			s_load.BeginAttempt();
		}
		else ClearPersistent(false);
	}

	void OnPostLoad(bool succeeded)
	{
		BuriedHighwayman::Reset();
		CoveredVehicle::Reset();
		PrimmDeathCar::Reset();
		AlienRecovery::Reset();
		s_alienEnabled = false;
		OwbHoverBike::Reset();
		CrashSite::Reset();
		s_wreckHidden = false;
		++s_generation;
		s_hoverRetry = false;
		s_highwaymanEnabled = s_deathCarEnabled = false;
		memset(s_coveredEnabled, 0, sizeof(s_coveredEnabled));
		s_recoveryPending = true;
		s_recoveryWait = 0;
		auto action = s_load.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore) {
			memcpy(s_state, s_before, sizeof(s_state));
			s_switches = s_beforeSwitches;
		} else if (action == HorseOwnershipPolicy::kLoadFinishClear) {
			memset(s_state, 0, sizeof(s_state));
			s_switches = kHiddenMask;
		}
		s_loading = false;
		s_appliedValid = false;
	}

	void ClearPersistent(bool loadingSave)
	{
		BuriedHighwayman::Reset();
		CoveredVehicle::Reset();
		PrimmDeathCar::Reset();
		AlienRecovery::Reset();
		s_alienEnabled = false;
		OwbHoverBike::Reset();
		CrashSite::Reset();
		s_wreckHidden = false;
		++s_generation;
		s_hoverRetry = false;
		s_highwaymanEnabled = s_deathCarEnabled = false;
		memset(s_coveredEnabled, 0, sizeof(s_coveredEnabled));
		s_recoveryPending = true;
		s_recoveryWait = 0;
		memset(s_state, 0, sizeof(s_state));
		s_switches = 0;
		s_appliedValid = false;
		if (loadingSave && s_load.SyntheticNewGame()) return;
		memset(s_before, 0, sizeof(s_before));
		s_beforeSwitches = 0;
		s_load.Reset();
	}
}
