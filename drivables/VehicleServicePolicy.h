#pragma once

#include "VehicleFuelPolicy.h"
#include <cstddef>
#include <cstdint>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables
{
	namespace VehicleServicePolicy
	{
		constexpr std::uint32_t kCarRepairToolsLocal = 0x000CA0;
		constexpr int kMaxRepairToolsPerService = 4;
		constexpr float kRearServiceBoundary = -60.0f;
		constexpr float kDirectHullHeadingOffset = 1.57079633f;
		constexpr std::uint8_t kServiceButtonCapacity = 6;
		constexpr std::uint8_t kServiceCardRowCount = 6;
		constexpr std::uint8_t kPendingMenuButton = 0xFF;

		enum VehicleFrame : std::uint8_t
		{
			kLegacyActorFrame,
			kDirectHullFrame
		};

		enum InteractionAction : std::uint8_t
		{
			kNoInteraction,
			kMount,
			kService,
			kTakeControl,
			kLocked,
			kRob,
			kBoard
		};

		enum VehicleClass : std::uint8_t
		{
			kRoadVehicle,
			kMotorcycle,
			kHumanPoweredRide,
			kHoverVehicle,
			kAircraft
		};

		enum ServiceVisualFamily : std::uint8_t
		{
			kServiceBakelite,
			kServiceChrome,
			kServiceUtility,
			kServiceHolo
		};

		enum TyreLayout : std::uint8_t
		{
			kNoTyres,
			kTwoTyres,
			kFourTyres
		};

		enum RefuelState : std::uint8_t
		{
			kNoFuelSystem,
			kRefuelReady,
			kTankFull,
			kNoJerryCan
		};

		using namespace VehicleFuelPolicy;

		enum ServiceMenuAction : std::uint8_t
		{
			kServiceClose,
			kServiceMount,
			kServiceStorage,
			kServiceRefuel,
			kServiceRepair,
			kServiceConfirmRefuel,
			kServiceConfirmRepair,
			kServiceBack,
			kServiceRestore,
			kServiceRamp
		};

		struct InteractionState
		{
			bool available = true;
			bool keyRequired = false;
			bool keyPresent = true;
			bool coasting = false;
			float mass = 0;
			float holdableMass = 0;	//the most a person can catch, anything heavier coasts to rest first
			float speed = HUGE_VALF; //m/s of a coasting ride, unmeasured is moving
			float holdableSpeed = 0; //m/s at or below which anything can be caught
			bool serviceAvailable = false;
			bool riddenByNpc = false;
			//the activator is at the door of a free seat, of a ride whose driver would not attack them or one theirs to crew
			bool seatOffered = false;
			float forward = 0;
		};

		struct ServiceSnapshot
		{
			char name[96] = {};
			char fault[128] = {};
			char restoration[128] = {};
			bool canRestore = false;
			std::uint32_t restorationPart = 0, restorationRepair = 0, restorationCount = 0;
			VehicleClass vehicleClass = kRoadVehicle;
			ServiceVisualFamily visualFamily = kServiceBakelite;
			int conditionPercent = -1;
			float missingHealth = 0;
			float maxHealth = 0;
			float repairSkill = 0;
			int cargoTools = 0, playerTools = 0;
			bool fuelAvailable = false;
			bool fuelCells = false;
			bool reactorCoolant = false;
			bool flamerFuel = false;
			float fuelGallons = 0;
			float fuelCapacityGallons = 0;
			RefuelState refuelState = kNoFuelSystem;
			bool storageAvailable = false;
			bool cargoWeightAvailable = false;
			float cargoWeight = 0;
			float cargoLimit = 0;
			TyreLayout tyreLayout = kNoTyres;
			std::uint8_t flatTyres = 0;
			std::uint8_t missingDoors = 0;
			bool glassShattered = false;
			std::uint8_t deadLamps = 0;
			std::uint8_t hoodState = 0;
			std::uint8_t bootState = 0;
			bool gunConfigured = false;
			bool missilesConfigured = false;
			bool equipmentUnlocked = true;
		};

		struct ServiceCardContent
		{
			char eyebrow[32] = {};
			char name[96] = {};
			char classLabel[32] = {};
			char rowLabel[kServiceCardRowCount][24] = {};
			char rowValue[kServiceCardRowCount][160] = {};
			char footer[256] = {};
		};

		struct ServiceActionMap
		{
			ServiceMenuAction action[kServiceButtonCapacity] = {};
			std::uint8_t count = 0;
		};


		inline std::uint8_t CountDamageBits(std::uint8_t value);

		struct RepairQuote
		{
			bool actionable = false;
			float missingHealth = 0;
			std::uint8_t flatTyres = 0;
			std::uint8_t missingDoors = 0;
			bool glassShattered = false;
			std::uint8_t deadLamps = 0;
			std::uint8_t hoodState = 0;
			std::uint8_t bootState = 0;
			int toolsRequired = 0;
			int toolsUsed = 0, cargoToolsUsed = 0, playerToolsUsed = 0;
			float maxHealth = 0, healthPerTool = 0, healthRestored = 0;
			int resultPercent = -1;
		};

		inline float RelativeForward(float vehicleYaw, VehicleFrame frame,
			float deltaX, float deltaY)
		{
			float heading = vehicleYaw
				+ (frame == kDirectHullFrame ? kDirectHullHeadingOffset : 0.0f);
			return std::sin(heading) * deltaX + std::cos(heading) * deltaY;
		}

		inline InteractionAction Classify(const InteractionState& state)
		{
			if (!state.available) return kNoInteraction;
			//a ride with someone on it is taken, not serviced, the lock still bites at the mount
			if (state.riddenByNpc) return state.seatOffered ? kBoard : kRob;
			if (state.keyRequired && !state.keyPresent) return kLocked;
			if (state.coasting)
				return state.mass <= state.holdableMass || state.speed <= state.holdableSpeed
					? kTakeControl
					: kNoInteraction;
			if (state.seatOffered) return kBoard;
			if (state.serviceAvailable && state.forward <= kRearServiceBoundary)
				return kService;
			return kMount;
		}

		inline void BuildActionVerb(char* output, std::size_t outputSize,
			const char* configuredPrompt)
		{
			if (!output || !outputSize) return;
			const char* prompt = configuredPrompt && configuredPrompt[0]
				? configuredPrompt : "Drive";
			std::size_t verbLength = std::strcspn(prompt, " ");
			if (!verbLength) {
				prompt = "Drive";
				verbLength = 5;
			}
			std::snprintf(output, outputSize, "%.*s", (int)verbLength, prompt);
			output[outputSize - 1] = '\0';
		}

		inline void BuildInteractionPrompt(char* output, std::size_t outputSize,
			const char* binding, InteractionAction action,
			const char* configuredPrompt, const char*)
		{
			if (!output || !outputSize) return;
			char label[128] = {};
			switch (action) {
				case kMount:
					BuildActionVerb(label, sizeof(label), configuredPrompt);
					break;
				case kService:
					std::snprintf(label, sizeof(label), "Service");
					break;
				case kTakeControl:
					std::snprintf(label, sizeof(label), "Take Control");
					break;
				case kLocked:
					std::snprintf(label, sizeof(label), "Locked");
					break;
				case kRob:
					std::snprintf(label, sizeof(label), "Steal");
					break;
				case kBoard:
					std::snprintf(label, sizeof(label), "Ride as passenger");
					break;
				default:
					output[0] = '\0';
					return;
			}
			label[sizeof(label) - 1] = '\0';
			if (binding && binding[0])
				std::snprintf(output, outputSize, "%s) %s", binding, label);
			else
				std::snprintf(output, outputSize, "%s", label);
			output[outputSize - 1] = '\0';
		}

		inline int ConditionPercent(float current, float base)
		{
			if (!std::isfinite(current) || !std::isfinite(base)
				|| current < 0 || base <= 0) return -1;
			float percent = current / base * 100.0f;
			if (percent < 0) percent = 0;
			if (percent > 100) percent = 100;
			return (int)(percent + 0.5f);
		}


		inline RepairQuote BuildRepairQuote(const ServiceSnapshot& snapshot)
		{
			RepairQuote quote;
			if (!std::isfinite(snapshot.maxHealth) || snapshot.maxHealth <= 0
				|| !std::isfinite(snapshot.missingHealth)) return quote;
			quote.maxHealth = snapshot.maxHealth;
			quote.missingHealth = std::isfinite(snapshot.missingHealth)
				&& snapshot.missingHealth > 0 ? snapshot.missingHealth : 0;
			if (quote.missingHealth > quote.maxHealth) quote.missingHealth = quote.maxHealth;
			float skill = std::isfinite(snapshot.repairSkill) ? snapshot.repairSkill : 0;
			if (skill < 0) skill = 0;
			if (skill > 100) skill = 100;
			quote.healthPerTool = quote.maxHealth * (0.30f + 0.003f * skill);
			quote.flatTyres = snapshot.flatTyres;
			quote.missingDoors = snapshot.missingDoors;
			quote.glassShattered = snapshot.glassShattered;
			quote.deadLamps = snapshot.deadLamps;
			quote.hoodState = snapshot.hoodState;
			quote.bootState = snapshot.bootState;
			quote.actionable = quote.missingHealth >= 1.0f || quote.flatTyres
				|| quote.missingDoors || quote.glassShattered || quote.deadLamps
				|| quote.hoodState || quote.bootState;
			if (!quote.actionable) return quote;
			//at least one whole toolbox for body-only damage; at most four for an empty health bar
			quote.toolsRequired = 1;
			while (quote.toolsRequired < kMaxRepairToolsPerService
				&& quote.healthPerTool * quote.toolsRequired < quote.missingHealth)
				++quote.toolsRequired;
			quote.cargoToolsUsed = snapshot.cargoTools > 0
				? (snapshot.cargoTools < quote.toolsRequired ? snapshot.cargoTools : quote.toolsRequired) : 0;
			int remaining = quote.toolsRequired - quote.cargoToolsUsed;
			quote.playerToolsUsed = snapshot.playerTools > 0
				? (snapshot.playerTools < remaining ? snapshot.playerTools : remaining) : 0;
			quote.toolsUsed = quote.cargoToolsUsed + quote.playerToolsUsed;
			quote.healthRestored = quote.healthPerTool * quote.toolsUsed;
			if (quote.healthRestored > quote.missingHealth) quote.healthRestored = quote.missingHealth;
			quote.resultPercent = ConditionPercent(quote.maxHealth - quote.missingHealth
				+ quote.healthRestored, quote.maxHealth);
			return quote;
		}

		inline bool SameRepairQuote(const RepairQuote& a, const RepairQuote& b)
		{
			return a.actionable == b.actionable && a.toolsRequired == b.toolsRequired
				&& a.cargoToolsUsed == b.cargoToolsUsed && a.playerToolsUsed == b.playerToolsUsed
				&& a.toolsUsed == b.toolsUsed && a.resultPercent == b.resultPercent
				&& std::fabs(a.maxHealth - b.maxHealth) < 0.01f
				&& std::fabs(a.healthPerTool - b.healthPerTool) < 0.01f
				&& std::fabs(a.healthRestored - b.healthRestored) < 0.01f
				&& a.flatTyres == b.flatTyres && a.missingDoors == b.missingDoors
				&& a.glassShattered == b.glassShattered && a.deadLamps == b.deadLamps
				&& a.hoodState == b.hoodState && a.bootState == b.bootState
				&& std::fabs(a.missingHealth - b.missingHealth) < 0.01f;
		}

		inline bool HasActionableRepair(const ServiceSnapshot& snapshot)
		{
			return snapshot.missingHealth >= 1.0f || snapshot.flatTyres
				|| snapshot.missingDoors || snapshot.glassShattered
				|| snapshot.deadLamps || snapshot.hoodState || snapshot.bootState;
		}

		inline bool HasUsefulService(bool storage, bool fuel, bool repairableDamage)
		{
			return storage || fuel || repairableDamage;
		}

		inline bool HasVisibleDamage(const ServiceSnapshot& snapshot)
		{
			return snapshot.missingHealth > 0 || snapshot.flatTyres
				|| snapshot.missingDoors || snapshot.glassShattered
				|| snapshot.deadLamps || snapshot.hoodState || snapshot.bootState;
		}

		inline ServiceActionMap BuildServiceActionMap(const ServiceSnapshot& snapshot)
		{
			ServiceActionMap map;
			if (!snapshot.fault[0]) map.action[map.count++] = kServiceMount;
			else if (snapshot.canRestore) map.action[map.count++] = kServiceRestore;
			if (snapshot.storageAvailable)
				map.action[map.count++] = kServiceStorage;
			if (snapshot.refuelState == kRefuelReady)
				map.action[map.count++] = kServiceRefuel;
			if (HasActionableRepair(snapshot))
				map.action[map.count++] = kServiceRepair;
			map.action[map.count++] = kServiceClose;
			return map;
		}

		inline bool ResolveServiceAction(const ServiceMenuAction* actions,
			std::uint8_t count, std::uint8_t button, ServiceMenuAction& action)
		{
			if (!actions || button == kPendingMenuButton || button >= count)
				return false;
			action = actions[button];
			return true;
		}

		inline const char* VehicleClassLabel(VehicleClass vehicleClass)
		{
			switch (vehicleClass) {
				case kMotorcycle: return "MOTORCYCLE";
				case kHumanPoweredRide: return "HUMAN-POWERED RIDE";
				case kHoverVehicle: return "HOVER VEHICLE";
				case kAircraft: return "AIRCRAFT";
				default: return "ROAD VEHICLE";
			}
		}

		inline char FoldAscii(char value)
		{
			return value >= 'A' && value <= 'Z' ? value + ('a' - 'A') : value;
		}

		inline bool EqualAsciiNoCase(const char* left, const char* right)
		{
			if (!left || !right) return false;
			while (*left && *right) {
				if (FoldAscii(*left++) != FoldAscii(*right++)) return false;
			}
			return !*left && !*right;
		}

		inline ServiceVisualFamily VisualFamilyForStyle(const char* style)
		{
			if (EqualAsciiNoCase(style, "chrome")) return kServiceChrome;
			if (EqualAsciiNoCase(style, "utility")) return kServiceUtility;
			if (EqualAsciiNoCase(style, "holo")) return kServiceHolo;
			return kServiceBakelite;
		}

		inline const char* ConfiguredVehicleName(const char* prompt)
		{
			if (!prompt) return nullptr;
			const char* name = std::strchr(prompt, ' ');
			if (!name) return nullptr;
			while (*name == ' ') name++;
			return *name ? name : nullptr;
		}

		inline void Append(char* output, std::size_t outputSize, const char* format, ...)
		{
			if (!output || !outputSize || !format) return;
			std::size_t used = std::strlen(output);
			if (used >= outputSize - 1) return;
			va_list args;
			va_start(args, format);
			std::vsnprintf(output + used, outputSize - used, format, args);
			va_end(args);
			output[outputSize - 1] = '\0';
		}

		inline void SetText(char* output, std::size_t outputSize,
			const char* format, ...)
		{
			if (!output || !outputSize || !format) return;
			va_list args;
			va_start(args, format);
			std::vsnprintf(output, outputSize, format, args);
			va_end(args);
			output[outputSize - 1] = '\0';
		}

		inline std::uint8_t CountDamageBits(std::uint8_t value);

		inline void AddServiceCardRow(ServiceCardContent& content,
			std::size_t& row, const char* label, const char* format, ...)
		{
			if (row >= kServiceCardRowCount || !label || !format) return;
			SetText(content.rowLabel[row], sizeof(content.rowLabel[row]), "%s", label);
			va_list args;
			va_start(args, format);
			std::vsnprintf(content.rowValue[row], sizeof(content.rowValue[row]),
				format, args);
			va_end(args);
			content.rowValue[row][sizeof(content.rowValue[row]) - 1] = '\0';
			row++;
		}

		inline void BuildServiceCardOverview(ServiceCardContent& content,
			const ServiceSnapshot& snapshot, const RefuelQuote& refuel,
			const RepairQuote& repair)
		{
			content = ServiceCardContent();
			SetText(content.eyebrow, sizeof(content.eyebrow), "VEHICLE SERVICE");
			SetText(content.name, sizeof(content.name), "%s",
				snapshot.name[0] ? snapshot.name : "Vehicle");
			SetText(content.classLabel, sizeof(content.classLabel), "%s",
				VehicleClassLabel(snapshot.vehicleClass));
			std::size_t row = 0;
			if (snapshot.fault[0]) AddServiceCardRow(content, row, "REQUIRES", "%s", snapshot.fault);
			if (snapshot.restoration[0]) AddServiceCardRow(content, row, snapshot.restorationPart ? "INSTALL" : "RESTORE", "%s", snapshot.restoration);
			if (snapshot.conditionPercent >= 0)
				AddServiceCardRow(content, row, "CONDITION", "%d%%",
					snapshot.conditionPercent);
			else AddServiceCardRow(content, row, "CONDITION", "UNAVAILABLE");
			if (snapshot.fuelAvailable && (snapshot.fuelCells || snapshot.reactorCoolant || snapshot.flamerFuel))
				AddServiceCardRow(content, row, snapshot.reactorCoolant ? "COOLANT" : snapshot.flamerFuel ? "FUEL"
																										  : "CHARGE",
					"%.1f%%",
					Percent(snapshot.fuelGallons, snapshot.fuelCapacityGallons));
			else if (snapshot.fuelAvailable)
				AddServiceCardRow(content, row, "FUEL", "%.1f / %.1f GAL",
					snapshot.fuelGallons, snapshot.fuelCapacityGallons);
			if (snapshot.storageAvailable) {
				if (!snapshot.cargoWeightAvailable)
					AddServiceCardRow(content, row, "CARGO", "UNAVAILABLE");
				else if (snapshot.cargoLimit > 0)
					AddServiceCardRow(content, row, "CARGO", "%.0f / %.0f LB", snapshot.cargoWeight, snapshot.cargoLimit);
				else if (snapshot.cargoWeight < 0.05f)
					AddServiceCardRow(content, row, "CARGO", "EMPTY");
				else AddServiceCardRow(content, row, "CARGO", "%.0f LB",
					snapshot.cargoWeight);
			}
			if (snapshot.tyreLayout == kTwoTyres) {
				const std::uint8_t flats = snapshot.flatTyres & 5;
				AddServiceCardRow(content, row, "TYRES", "%s",
					!flats ? "ALL OK" : flats == 5 ? "BOTH FLAT"
					: flats & 1 ? "FRONT FLAT" : "REAR FLAT");
			}
			else if (snapshot.tyreLayout == kFourTyres) {
				char tyres[48] = {};
				const std::uint8_t flats = snapshot.flatTyres & 15;
				if (!flats) SetText(tyres, sizeof(tyres), "ALL OK");
				else {
					SetText(tyres, sizeof(tyres), "FLAT:");
					if (flats & 1) Append(tyres, sizeof(tyres), " FL");
					if (flats & 2) Append(tyres, sizeof(tyres), " FR");
					if (flats & 4) Append(tyres, sizeof(tyres), " RL");
					if (flats & 8) Append(tyres, sizeof(tyres), " RR");
				}
				AddServiceCardRow(content, row, "TYRES", "%s", tyres);
			}

			std::uint8_t bodyFaults = CountDamageBits(snapshot.missingDoors & 15);
			if (snapshot.glassShattered) bodyFaults++;
			bodyFaults += CountDamageBits(snapshot.deadLamps & 3);
			if (snapshot.hoodState) bodyFaults++;
			if (snapshot.bootState) bodyFaults++;
			if (!bodyFaults) AddServiceCardRow(content, row, "BODY", "INTACT");
			else if (bodyFaults > 1)
				AddServiceCardRow(content, row, "BODY", "%u FAULTS", (unsigned)bodyFaults);
			else if (snapshot.missingDoors & 1)
				AddServiceCardRow(content, row, "BODY", "LEFT DOOR MISSING");
			else if (snapshot.missingDoors & 2)
				AddServiceCardRow(content, row, "BODY", "RIGHT DOOR MISSING");
			else if (snapshot.missingDoors & 4)
				AddServiceCardRow(content, row, "BODY", "REAR LEFT DOOR MISSING");
			else if (snapshot.missingDoors & 8)
				AddServiceCardRow(content, row, "BODY", "REAR RIGHT DOOR MISSING");
			else if (snapshot.bootState)
				AddServiceCardRow(content, row, "BODY", "%s", snapshot.bootState == 1 ? "BOOT AJAR" : "BOOT MISSING");
			else if (snapshot.glassShattered)
				AddServiceCardRow(content, row, "BODY", "GLASS SHATTERED");
			else if (snapshot.deadLamps)
				AddServiceCardRow(content, row, "BODY", "HEADLAMP SHATTERED");
			else AddServiceCardRow(content, row, "BODY", "%s",
				snapshot.hoodState == 1 ? "HOOD AJAR" : "HOOD MISSING");

			char equipment[96] = {};
			if (!snapshot.gunConfigured && !snapshot.missilesConfigured)
				SetText(equipment, sizeof(equipment), "STANDARD");
			else if (snapshot.gunConfigured && snapshot.missilesConfigured)
				SetText(equipment, sizeof(equipment), "GUN + MISSILES");
			else SetText(equipment, sizeof(equipment), "%s",
				snapshot.gunConfigured ? "GUN" : "MISSILES");
			if ((snapshot.gunConfigured || snapshot.missilesConfigured)
				&& !snapshot.equipmentUnlocked)
				Append(equipment, sizeof(equipment), " (LOCKED)");
			AddServiceCardRow(content, row, "EQUIPMENT", "%s", equipment);

			if (refuel.systemAvailable) {
				if (refuel.coolant && CanRefuel(refuel))
					Append(content.footer, sizeof(content.footer), "TOP UP: %d %s FROM %s",
						refuel.count, ItemName(refuel), refuel.source == kRefuelFromCargo ? "CARGO" : "INVENTORY");
				else if (refuel.coolant)
					Append(content.footer, sizeof(content.footer), "COOLANT: %s",
						refuel.tankFull ? "FULL" : "REACTOR COOLANT NEEDED");
				else if (refuel.cells && CanRefuel(refuel))
					Append(content.footer, sizeof(content.footer), "RECHARGE: %d %s FROM %s",
						refuel.count, ItemName(refuel), refuel.source == kRefuelFromCargo ? "CARGO" : "INVENTORY");
				else if (refuel.cells)
					Append(content.footer, sizeof(content.footer), "RECHARGE: %s",
						refuel.tankFull ? "FULLY CHARGED" : "ENERGY CELLS OR MICROFUSION CELLS NEEDED");
				else if (CanRefuel(refuel))
					Append(content.footer, sizeof(content.footer),
						"REFUEL: %s  %.1f > %.1f GAL  (%d CAN%s)",
						refuel.source == kRefuelFromCargo ? "CARGO" : "INVENTORY",
						refuel.currentLitres / 3.785f, refuel.resultLitres / 3.785f,
						refuel.count, refuel.count == 1 ? "" : "S");
				else Append(content.footer, sizeof(content.footer), "REFUEL: %s",
					refuel.tankFull ? "TANK FULL" : "JERRY CAN NEEDED");
			}
			if (content.footer[0]) Append(content.footer, sizeof(content.footer), "\n");
			if (repair.actionable && repair.toolsUsed)
				Append(content.footer, sizeof(content.footer), "REPAIR: CONSUMES %d CAR REPAIR TOOLS; TO %d%%", repair.toolsUsed, repair.resultPercent);
			else if (repair.actionable)
				Append(content.footer, sizeof(content.footer), "REPAIR: CAR REPAIR TOOLS NEEDED");
			else Append(content.footer, sizeof(content.footer), "REPAIR: NOT NEEDED");
		}

		inline void BuildRefuelCardContent(ServiceCardContent& content,
			const ServiceSnapshot& snapshot, const RefuelQuote& quote)
		{
			content = ServiceCardContent();
			SetText(content.eyebrow, sizeof(content.eyebrow), "%s", quote.coolant ? "CONFIRM COOLANT TOP-UP" : quote.cells ? "CONFIRM RECHARGE" : "CONFIRM REFUEL");
			SetText(content.name, sizeof(content.name), "%s",
				snapshot.name[0] ? snapshot.name : "Vehicle");
			SetText(content.classLabel, sizeof(content.classLabel), "%d %s", quote.count, ItemName(quote));
			std::size_t row = 0;
			AddServiceCardRow(content, row, "SOURCE", "%s",
				quote.source == kRefuelFromCargo ? "VEHICLE CARGO" : "PLAYER INVENTORY");
			if (quote.cells || quote.coolant) {
				AddServiceCardRow(content, row, "CURRENT", "%.1f%%", Percent(quote.currentLitres, quote.capacityLitres));
				AddServiceCardRow(content, row, "AFTER", "%.1f%%", Percent(quote.resultLitres, quote.capacityLitres));
				SetText(content.footer, sizeof(content.footer), "CONSUMES %d %s", quote.count, ItemName(quote));
				if (quote.coolant) Append(content.footer, sizeof(content.footer), "; EXCESS COOLANT IS LOST");
				return;
			}
			AddServiceCardRow(content, row, "CURRENT", "%.1f GAL",
				quote.currentLitres / 3.785f);
			AddServiceCardRow(content, row, "AFTER", "%.1f GAL",
				quote.resultLitres / 3.785f);
			AddServiceCardRow(content, row, "CAPACITY", "%.1f GAL",
				quote.capacityLitres / 3.785f);
			SetText(content.footer, sizeof(content.footer),
				"CONSUMES %d JERRY CAN%s; EXCESS FUEL IS LOST", quote.count, quote.count == 1 ? "" : "S");
		}

		inline void BuildRepairContext(char* output, std::size_t size, const RepairQuote& quote)
		{
			if (!quote.actionable) SetText(output, size, "No repairs needed.");
			else if (!quote.toolsUsed)
				SetText(output, size, "Requires Car Repair Tools in cargo or your inventory. %d needed for full repair.", quote.toolsRequired);
			else SetText(output, size,
				"Uses %d Car Repair Tools (%d cargo, %d carried). Condition %d%% -> %d%%. %s Also fixes tyre/body faults.",
				quote.toolsUsed, quote.cargoToolsUsed, quote.playerToolsUsed,
				ConditionPercent(quote.maxHealth - quote.missingHealth, quote.maxHealth),
				quote.resultPercent, quote.toolsUsed < quote.toolsRequired ? "Partial repair." : "Full repair.");
		}

		inline void BuildRepairCardContent(ServiceCardContent& content,
			const ServiceSnapshot& snapshot, const RepairQuote& quote)
		{
			content = ServiceCardContent();
			SetText(content.eyebrow, sizeof(content.eyebrow), "CONFIRM REPAIR");
			SetText(content.name, sizeof(content.name), "%s",
				snapshot.name[0] ? snapshot.name : "Vehicle");
			SetText(content.classLabel, sizeof(content.classLabel), "%s",
				quote.toolsUsed < quote.toolsRequired ? "PARTIAL REPAIR" : "FULL REPAIR");
			std::size_t row = 0;
			AddServiceCardRow(content, row, "CONDITION", "%d%% -> %d%%",
				ConditionPercent(quote.maxHealth - quote.missingHealth, quote.maxHealth), quote.resultPercent);
			AddServiceCardRow(content, row, "PER TOOLBOX", "+%.1f%% CONDITION",
				quote.maxHealth > 0 ? quote.healthPerTool / quote.maxHealth * 100 : 0);
			AddServiceCardRow(content, row, "CARGO", "%d TOOLBOXES", quote.cargoToolsUsed);
			AddServiceCardRow(content, row, "INVENTORY", "%d TOOLBOXES", quote.playerToolsUsed);
			AddServiceCardRow(content, row, "TYRES / BODY", "FIX SUPPORTED FAULTS");
			AddServiceCardRow(content, row, "TOTAL", "%d CAR REPAIR TOOLS", quote.toolsUsed);
			SetText(content.footer, sizeof(content.footer),
				"CONSUMES WHOLE TOOLBOXES; %d NEEDED FOR FULL REPAIR", quote.toolsRequired);
		}

		inline void BuildRefuelConfirmation(char* output, std::size_t outputSize,
			const char* vehicleName, const RefuelQuote& quote)
		{
			if (!output || !outputSize) return;
			output[0] = '\0';
			if (quote.cells || quote.coolant) {
				Append(output, outputSize, "%s\n\n%s from %s: %d %s\n",
					vehicleName && vehicleName[0] ? vehicleName : "Vehicle",
					ActionName(quote.cells, quote.coolant),
					quote.source == kRefuelFromCargo ? "cargo" : "player inventory", quote.count, ItemName(quote));
				Append(output, outputSize, "%.1f%% -> %.1f%%\n",
					Percent(quote.currentLitres, quote.capacityLitres), Percent(quote.resultLitres, quote.capacityLitres));
				Append(output, outputSize, "%s", quote.coolant
					? "Excess coolant from the last can is lost.\n\nConfirm coolant top-up?" : "\nConfirm recharge?");
				return;
			}
			Append(output, outputSize, "%s\n\nRefuel from %s: %d %s\n",
				vehicleName && vehicleName[0] ? vehicleName : "Vehicle",
				SourceName(quote), quote.count, ItemName(quote));
			Append(output, outputSize, "%.1f -> %.1f / %.1f gal\nExcess fuel from the last can is lost.\n\nConfirm refuel?",
				quote.currentLitres / 3.785f, quote.resultLitres / 3.785f,
				quote.capacityLitres / 3.785f);
		}

		inline std::uint8_t CountDamageBits(std::uint8_t value)
		{
			std::uint8_t count = 0;
			for (; value; value >>= 1) count += value & 1;
			return count;
		}

		inline void BuildRepairConfirmation(char* output, std::size_t outputSize,
			const char* vehicleName, const RepairQuote& quote)
		{
			if (!output || !outputSize) return;
			output[0] = '\0';
			Append(output, outputSize, "%s\n\nRepair:\n",
				vehicleName && vehicleName[0] ? vehicleName : "Vehicle");
			if (quote.missingHealth >= 1.0f)
				Append(output, outputSize, "Health: +%.0f\n", quote.healthRestored);
			if (quote.flatTyres)
				Append(output, outputSize, "Tyres: %u\n",
					(unsigned)CountDamageBits(quote.flatTyres));
			if (quote.missingDoors)
				Append(output, outputSize, "Doors: %u\n",
					(unsigned)CountDamageBits(quote.missingDoors));
			if (quote.glassShattered) Append(output, outputSize, "Glass: restore\n");
			if (quote.deadLamps)
				Append(output, outputSize, "Lamps: %u\n",
					(unsigned)CountDamageBits(quote.deadLamps & 3));
			if (quote.hoodState) Append(output, outputSize, "Hood: restore\n");
			if (quote.bootState) Append(output, outputSize, "Boot: restore\n");
			Append(output, outputSize, "\nCondition: %d%% -> %d%%\nConsumes: %d Car Repair Tools\n%d from cargo, %d from your inventory.\n%s\n\nConfirm repair?",
				ConditionPercent(quote.maxHealth - quote.missingHealth, quote.maxHealth), quote.resultPercent,
				quote.toolsUsed, quote.cargoToolsUsed, quote.playerToolsUsed,
				quote.toolsUsed < quote.toolsRequired ? "Partial repair: more tools needed to reach 100%." : "Full repair.");
		}

		inline void BuildServiceOverview(char* output, std::size_t outputSize,
			const ServiceSnapshot& snapshot)
		{
			if (!output || !outputSize) return;
			output[0] = '\0';
			Append(output, outputSize, "%s\n%s\n\n",
				snapshot.name[0] ? snapshot.name : "Vehicle",
				VehicleClassLabel(snapshot.vehicleClass));
			if (snapshot.fault[0]) Append(output, outputSize, "%s\n\n", snapshot.fault);
			if (snapshot.restoration[0]) Append(output, outputSize, "%s: %s\n\n", snapshot.restorationPart ? "Install" : "Restore", snapshot.restoration);
			if (snapshot.conditionPercent >= 0)
				Append(output, outputSize, "Condition: %d%%\n", snapshot.conditionPercent);
			else
				Append(output, outputSize, "Condition: Unavailable\n");
			if (snapshot.fuelAvailable && (snapshot.fuelCells || snapshot.reactorCoolant || snapshot.flamerFuel))
				Append(output, outputSize, "%s: %.1f%%\n", snapshot.reactorCoolant ? "Coolant" : snapshot.flamerFuel ? "Fuel"
																													 : "Charge",
					Percent(snapshot.fuelGallons, snapshot.fuelCapacityGallons));
			else if (snapshot.fuelAvailable)
				Append(output, outputSize, "Fuel: %.1f / %.1f gal\n",
					snapshot.fuelGallons, snapshot.fuelCapacityGallons);
			if (snapshot.storageAvailable) {
				if (!snapshot.cargoWeightAvailable)
					Append(output, outputSize, "Cargo: Unavailable\n");
				else if (snapshot.cargoLimit > 0)
					Append(output, outputSize, "Cargo: %.0f / %.0f lb\n", snapshot.cargoWeight, snapshot.cargoLimit);
				else if (snapshot.cargoWeight < 0.05f)
					Append(output, outputSize, "Cargo: Empty\n");
				else
					Append(output, outputSize, "Cargo: %.0f lb\n", snapshot.cargoWeight);
			}
			if (snapshot.tyreLayout == kTwoTyres) {
				Append(output, outputSize, "Tyres: Front %s  Rear %s\n",
					snapshot.flatTyres & 1 ? "FLAT" : "OK",
					snapshot.flatTyres & 4 ? "FLAT" : "OK");
			}
			else if (snapshot.tyreLayout == kFourTyres) {
				Append(output, outputSize, "Tyres: FL %s  FR %s  RL %s  RR %s\n",
					snapshot.flatTyres & 1 ? "FLAT" : "OK",
					snapshot.flatTyres & 2 ? "FLAT" : "OK",
					snapshot.flatTyres & 4 ? "FLAT" : "OK",
					snapshot.flatTyres & 8 ? "FLAT" : "OK");
			}
			Append(output, outputSize, "Body: ");
			bool bodyPart = false;
			auto addBodyPart = [&](const char* text) {
				Append(output, outputSize, "%s%s", bodyPart ? ", " : "", text);
				bodyPart = true;
			};
			if (snapshot.missingDoors & 1) addBodyPart("left door missing");
			if (snapshot.missingDoors & 2) addBodyPart("right door missing");
			if (snapshot.missingDoors & 4) addBodyPart("rear left door missing");
			if (snapshot.missingDoors & 8) addBodyPart("rear right door missing");
			if (snapshot.bootState == 1) addBodyPart("boot latch broken");
			else if (snapshot.bootState >= 2) addBodyPart("boot missing");
			if (snapshot.glassShattered) addBodyPart("glass broken");
			if (snapshot.deadLamps) addBodyPart("headlamp shattered");
			if (snapshot.hoodState == 1) addBodyPart("hood ajar");
			else if (snapshot.hoodState >= 2) addBodyPart("hood missing");
			if (!bodyPart) Append(output, outputSize, "Intact");
			Append(output, outputSize, "\nEquipment: ");
			if (!snapshot.gunConfigured && !snapshot.missilesConfigured)
				Append(output, outputSize, "Standard");
			else if (snapshot.gunConfigured && snapshot.missilesConfigured)
				Append(output, outputSize, "Gun + missiles");
			else
				Append(output, outputSize, "%s",
					snapshot.gunConfigured ? "Gun" : "Missiles");
			if ((snapshot.gunConfigured || snapshot.missilesConfigured)
				&& !snapshot.equipmentUnlocked)
				Append(output, outputSize, " (locked)");
			Append(output, outputSize, "\n");
			if (snapshot.refuelState == kTankFull)
				Append(output, outputSize, "%s\n", snapshot.reactorCoolant ? "Coolant: Full" : snapshot.fuelCells ? "Recharge: Fully charged" : "Refuel: Tank full");
			else if (snapshot.refuelState == kNoJerryCan)
				Append(output, outputSize, "%s\n", snapshot.reactorCoolant ? "Coolant: Need Reactor Coolant" : snapshot.fuelCells ? "Recharge: Need Energy Cells or Microfusion Cells"
						: snapshot.flamerFuel                                                                                     ? "Refuel: Need Flamer Fuel"
																																  : "Refuel: Need a jerry can");
			if (!HasVisibleDamage(snapshot))
				Append(output, outputSize, "Repair: No repairs needed\n");
		}
	}
}
