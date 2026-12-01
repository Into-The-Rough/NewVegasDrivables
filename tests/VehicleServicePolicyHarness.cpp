#include "../drivables/VehicleServicePolicy.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <climits>
#include <initializer_list>

using namespace Drivables::VehicleServicePolicy;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b)
{
	return std::fabs(a - b) <= 0.001f;
}

int main()
{
	ServiceSnapshot scaled;
	scaled.maxHealth = 1600;
	scaled.missingHealth = 1440;
	scaled.cargoTools = 1;
	scaled.playerTools = 3;
	for (float skill : {0.0f, 25.0f, 50.0f, 75.0f, 100.0f}) {
		scaled.repairSkill = skill;
		auto quote = BuildRepairQuote(scaled);
		Check(Near(quote.healthPerTool, 480 + 4.8f * skill)
			&& quote.resultPercent == 100 && quote.cargoToolsUsed == 1
			&& quote.healthRestored == 1440, "repair skill scales percentage health and bulk fills damage");
	}
	scaled.repairSkill = 50;
	scaled.playerTools = 0;
	auto partial = BuildRepairQuote(scaled);
	Check(partial.toolsRequired == 2 && partial.toolsUsed == 1
		&& Near(partial.healthRestored, 720) && partial.resultPercent == 55,
		"one box partially repairs 10 to 55 percent at Repair 50");
	char repairContext[160] = {};
	BuildRepairContext(repairContext, sizeof(repairContext), partial);
	Check(std::strstr(repairContext, "Uses 1 Car Repair Tools (1 cargo, 0 carried)")
		&& std::strstr(repairContext, "10% -> 55%") && std::strstr(repairContext, "Partial repair.")
		&& std::strstr(repairContext, "tyre/body faults."), "wheel shows cost, source, result and partial repair within its buffer");
	scaled.cargoTools = 0;
	BuildRepairContext(repairContext, sizeof(repairContext), BuildRepairQuote(scaled));
	Check(std::strstr(repairContext, "2 needed for full repair"), "missing supplies explains the full repair requirement");
	scaled.cargoTools = INT_MAX; scaled.playerTools = INT_MAX;
	scaled.repairSkill = 200;
	Check(Near(BuildRepairQuote(scaled).healthPerTool, 960)
		&& BuildRepairQuote(scaled).toolsUsed == 2, "boosted skill clamps to 100 and large inventory counts stay bounded");
	scaled.repairSkill = -10;
	Check(Near(BuildRepairQuote(scaled).healthPerTool, 480), "negative skill clamps to zero");
	scaled.repairSkill = NAN;
	Check(Near(BuildRepairQuote(scaled).healthPerTool, 480), "invalid skill uses the minimum repair yield");
	scaled.maxHealth = NAN;
	Check(!BuildRepairQuote(scaled).actionable, "invalid vehicle health refuses a repair quote");
	scaled.maxHealth = 1600; scaled.missingHealth = INFINITY;
	Check(!BuildRepairQuote(scaled).actionable, "nonfinite missing health refuses a repair quote");
	scaled.missingHealth = 0;
	Check(!BuildRepairQuote(scaled).toolsUsed, "healthy vehicles consume nothing");
	scaled.flatTyres = 1;
	Check(BuildRepairQuote(scaled).toolsUsed == 1 && BuildRepairQuote(scaled).healthRestored == 0,
		"body-only repair uses one whole toolbox with zero health gain");
	scaled.missingHealth = 1; scaled.flatTyres = 0;
	Check(BuildRepairQuote(scaled).toolsUsed == 1 && BuildRepairQuote(scaled).healthRestored == 1,
		"small repairs use one whole toolbox and discard excess capacity");
	ServiceSnapshot rearDamage;
	rearDamage.maxHealth = 100;
	rearDamage.playerTools = 1;
	rearDamage.missingDoors = 12;
	Check(BuildRepairQuote(rearDamage).toolsRequired == 1, "both rear doors are repaired with one toolbox");
	rearDamage.missingDoors = 0;rearDamage.bootState = 2;
	Check(BuildRepairQuote(rearDamage).actionable && HasVisibleDamage(rearDamage), "boot-only damage enables repair");
	ServiceCardContent rearCard;RefuelQuote noFuel;
	BuildServiceCardOverview(rearCard, rearDamage, noFuel, BuildRepairQuote(rearDamage));
	bool bootNamed=false;for(auto& value:rearCard.rowValue)bootNamed |= std::strstr(value,"BOOT MISSING")!=nullptr;
	Check(bootNamed, "service card identifies a missing boot");

	constexpr float halfPi = 1.57079633f;
	const float points[][2] = {
		{ 0, 100 }, { 100, 0 }, { 0, -59.99f }, { 0, -60 }, { 0, -100 }
	};
	bool frameParity = true;
	for (const auto& point : points) {
		float legacy = RelativeForward(0, kLegacyActorFrame, point[0], point[1]);
		float hull = RelativeForward(-halfPi, kDirectHullFrame, point[0], point[1]);
		if (!Near(legacy, hull)) frameParity = false;
	}
	Check(frameParity, "direct hull and legacy actor frames agree");
	Check(Near(RelativeForward(0, kLegacyActorFrame, 0, 100), 100)
		&& Near(RelativeForward(0, kLegacyActorFrame, 100, 0), 0)
		&& Near(RelativeForward(0, kLegacyActorFrame, 0, -100), -100),
		"front side and rear approaches use vehicle forward");

	InteractionState state;
	state.serviceAvailable = true;
	state.forward = -59.99f;
	Check(Classify(state) == kMount, "near side of rear plane mounts");
	state.forward = kRearServiceBoundary;
	Check(Classify(state) == kService, "rear plane boundary opens service");
	state.forward = -100;
	Check(Classify(state) == kService, "rear approach opens service");
	state.serviceAvailable = false;
	Check(Classify(state) == kMount, "ride without service capability mounts everywhere");
	state.serviceAvailable = true;
	state.coasting = true;
	Check(Classify(state) == kTakeControl, "coasting overrides stationary service");
	state.mass = 30;
	state.holdableMass = 150;
	Check(Classify(state) == kTakeControl, "a coasting bicycle can be caught");
	state.mass = 300;
	Check(Classify(state) == kNoInteraction, "a coasting motorcycle is not caught or serviced");
	state.holdableSpeed = 2;
	state.speed = 2.5f;
	Check(Classify(state) == kNoInteraction, "a heavy ride still rolling is not caught");
	state.speed = 2;
	Check(Classify(state) == kTakeControl, "a heavy ride rolling at walking pace can be caught");
	state.speed = 0.1f;
	Check(Classify(state) == kTakeControl, "a heavy ride creeping to rest can be caught");
	state.speed = std::nanf("");
	Check(Classify(state) == kNoInteraction, "an unreadable coast speed counts as moving");
	state.speed = InteractionState().speed;
	Check(Classify(state) == kNoInteraction, "an unmeasured coast counts as moving");
	state.holdableSpeed = 0;
	state.mass = 30;
	state.keyRequired = true;
	state.keyPresent = false;
	Check(Classify(state) == kLocked, "key gate remains authoritative while coasting");
	state.available = false;
	Check(Classify(state) == kNoInteraction, "unavailable vehicle has no interaction");
	state.available = true;
	state.riddenByNpc = true;
	Check(Classify(state) == kRob, "a ridden bike is robbed even when locked and coasting");
	state.keyRequired = false;
	state.coasting = false;
	state.forward = -100;
	Check(Classify(state) == kRob, "a ridden bike is robbed from the rear too");
	state.seatOffered = true;
	Check(Classify(state) == kBoard, "a ridden craft is boarded at the door of a free seat");
	state.riddenByNpc = false;
	Check(Classify(state) == kBoard, "an empty ride is boarded at the door of a free seat too");
	state.keyRequired = true;
	state.keyPresent = false;
	Check(Classify(state) == kLocked, "a locked ride offers no seat");
	state.keyRequired = false;
	state.keyPresent = true;
	state.seatOffered = false;
	state.riddenByNpc = false;
	state.available = false;
	Check(Classify(state) == kNoInteraction, "the rob flag never revives an unavailable vehicle");

	char prompt[64] = {};
	BuildInteractionPrompt(prompt, sizeof(prompt), "E", kMount,
		"Drive Highwayman", "Highwayman");
	Check(!std::strcmp(prompt, "E) Drive"),
		"mount prompt leaves the target name to the hud");
	BuildInteractionPrompt(prompt, sizeof(prompt), "E", kMount,
		"Ride Bicycle", "Bicycle");
	Check(!std::strcmp(prompt, "E) Ride"),
		"configured action verb is preserved");
	BuildInteractionPrompt(prompt, sizeof(prompt), "A", kService,
		"Drive Highwayman", "Highwayman");
	Check(!std::strcmp(prompt, "A) Service"),
		"service prompt does not duplicate the target name");
	BuildInteractionPrompt(prompt, sizeof(prompt), "Mouse 3", kTakeControl,
		"Drive Highwayman", "Highwayman");
	Check(!std::strcmp(prompt, "Mouse 3) Take Control"),
		"moving claim has an exact prompt");
	BuildInteractionPrompt(prompt, sizeof(prompt), "E", kRob, "Ride Bicycle", "");
	Check(!std::strcmp(prompt, "E) Steal"), "steal prompt names the act, not the ride");
	BuildInteractionPrompt(prompt, sizeof(prompt), "E", kBoard, "Fly Vertibird", "");
	Check(!std::strcmp(prompt, "E) Ride as passenger"), "a door seat's prompt is the whole phrase");
	BuildInteractionPrompt(prompt, sizeof(prompt), "", kLocked,
		"Drive Highwayman", "Highwayman");
	Check(!std::strcmp(prompt, "Locked"), "locked prompt needs no input binding");
	BuildInteractionPrompt(prompt, sizeof(prompt), "E", kMount, "", "");
	Check(!std::strcmp(prompt, "E) Drive"), "missing configured prompt falls back to Drive");
	BuildInteractionPrompt(prompt, sizeof(prompt), "E", kNoInteraction, "Drive", "");
	Check(!prompt[0], "no interaction produces no prompt");
	char bounded[8];
	std::memset(bounded, 'x', sizeof(bounded));
	BuildInteractionPrompt(bounded, sizeof(bounded), "Mouse 3", kService,
		"Drive", "A Vehicle Name Longer Than The Buffer");
	Check(bounded[sizeof(bounded) - 1] == '\0', "prompt output remains bounded");

	Check(ConditionPercent(68, 100) == 68
		&& ConditionPercent(120, 100) == 100
		&& ConditionPercent(0, 100) == 0,
		"condition display clamps to a whole percentage");
	Check(ConditionPercent(-1, 100) == -1
		&& ConditionPercent(20, 0) == -1
		&& ConditionPercent(NAN, 100) == -1,
		"invalid condition inputs fail closed");
	Check(HasUsefulService(true, false, false)
		&& HasUsefulService(false, true, false)
		&& HasUsefulService(false, false, true)
		&& !HasUsefulService(false, false, false),
		"storage fuel and damage independently enable service");

	ServiceSnapshot snapshot;
	std::snprintf(snapshot.name, sizeof(snapshot.name), "Highwayman");
	snapshot.conditionPercent = 68;
	snapshot.missingHealth = 32;
	snapshot.maxHealth = 100;
	snapshot.repairSkill = 50;
	snapshot.cargoTools = 4;
	snapshot.fuelAvailable = true;
	snapshot.fuelGallons = 8.4f;
	snapshot.fuelCapacityGallons = 15.9f;
	snapshot.refuelState = kRefuelReady;
	snapshot.storageAvailable = true;
	snapshot.cargoWeightAvailable = true;
	snapshot.cargoWeight = 126;
	snapshot.tyreLayout = kFourTyres;
	snapshot.flatTyres = 2;
	snapshot.missingDoors = 2;
	snapshot.glassShattered = true;
	snapshot.gunConfigured = true;
	snapshot.equipmentUnlocked = false;
	char overview[768] = {};
	BuildServiceOverview(overview, sizeof(overview), snapshot);
	Check(std::strstr(overview, "Highwayman\nROAD VEHICLE")
		&& std::strstr(overview, "Condition: 68%")
		&& std::strstr(overview, "Fuel: 8.4 / 15.9 gal")
		&& std::strstr(overview, "Cargo: 126 lb"),
		"overview presents identity condition fuel and cargo");
	{
		ServiceSnapshot limited = snapshot;
		limited.cargoLimit = 600;
		BuildServiceOverview(overview, sizeof(overview), limited);
		Check(std::strstr(overview, "Cargo: 126 / 600 lb"), "limited overview shows used and maximum cargo");
		limited.cargoWeight = 0;
		BuildServiceOverview(overview, sizeof(overview), limited);
		Check(std::strstr(overview, "Cargo: 0 / 600 lb"), "empty storage still displays its capacity");
		limited.cargoWeight = 750;
		BuildServiceOverview(overview, sizeof(overview), limited);
		Check(std::strstr(overview, "Cargo: 750 / 600 lb"), "existing overload is reported without clamping its contents");
		BuildServiceOverview(overview, sizeof(overview), snapshot);
	}
	Check(std::strstr(overview, "FR FLAT")
		&& std::strstr(overview, "right door missing")
		&& std::strstr(overview, "glass broken")
		&& std::strstr(overview, "Equipment: Gun (locked)"),
		"overview summarizes tyre body and equipment state");
	ServiceActionMap actions = BuildServiceActionMap(snapshot);
	Check(actions.count == 5
		&& actions.action[0] == kServiceMount
		&& actions.action[1] == kServiceStorage
		&& actions.action[2] == kServiceRefuel
		&& actions.action[3] == kServiceRepair
		&& actions.action[4] == kServiceClose,
		"drive leads the service actions and close remains last");
	ServiceSnapshot broken = snapshot;
	std::strcpy(broken.fault, "Motor controller missing.");
	std::strcpy(broken.restoration, "1 Cart motor controller, Repair 40");
	broken.fuelAvailable = false;
	broken.refuelState = kNoFuelSystem;
	auto brokenActions = BuildServiceActionMap(broken);
	bool blockedDrive = true, blockedFuel = true, hasStorage = false;
	for (unsigned i = 0; i < brokenActions.count; i++) {
		blockedDrive &= brokenActions.action[i] != kServiceMount;
		blockedFuel &= brokenActions.action[i] != kServiceRefuel;
		hasStorage |= brokenActions.action[i] == kServiceStorage;
	}
	Check(blockedDrive && blockedFuel && hasStorage, "missing component gates driving without hiding storage or adding fuel");
	BuildServiceOverview(overview, sizeof(overview), broken);
	Check(std::strstr(overview, "Motor controller missing.")
		&& std::strstr(overview, "Repair 40"), "inspection explains the component and skill gate");
	broken.canRestore = true;
	brokenActions = BuildServiceActionMap(broken);
	Check(brokenActions.action[0] == kServiceRestore, "meeting the recipe offers installation instead of driving");
	broken.fault[0] = 0;
	brokenActions = BuildServiceActionMap(broken);
	Check(brokenActions.action[0] == kServiceMount, "installing the component restores the drive action");

	ServiceMenuAction selected = kServiceClose;
	Check(ResolveServiceAction(actions.action, actions.count, 0, selected)
		&& selected == kServiceMount
		&& !ResolveServiceAction(actions.action, actions.count,
			kPendingMenuButton, selected)
		&& !ResolveServiceAction(actions.action, actions.count,
			actions.count, selected),
		"zero is a real drive result while pending and out of range do not resolve");

	RepairQuote repair = BuildRepairQuote(snapshot);
	Check(repair.actionable && repair.toolsRequired == 1
		&& repair.missingHealth == 32 && repair.flatTyres == 2
		&& repair.missingDoors == 2 && repair.glassShattered,
		"one toolbox covers the listed damage at Repair 50");
	char confirmation[384] = {};
	BuildRepairConfirmation(confirmation, sizeof(confirmation), snapshot.name, repair);
	Check(std::strstr(confirmation, "Health: +32")
		&& std::strstr(confirmation, "Tyres: 1")
		&& std::strstr(confirmation, "Doors: 1")
		&& std::strstr(confirmation, "Glass: restore")
		&& std::strstr(confirmation, "Consumes: 1 Car Repair Tools"),
		"repair confirmation names every restored system and exact total");

	RefuelQuote refuel = BuildRefuelQuote(31.8f, 60.2f, 1, 1);
	Check(CanRefuel(refuel) && refuel.source == kRefuelFromCargo
		&& std::fabs(refuel.resultLitres - 51.8f) < 0.01f,
		"refuel quote chooses cargo first and adds twenty litres");
	BuildRefuelConfirmation(confirmation, sizeof(confirmation), snapshot.name, refuel);
	Check(std::strstr(confirmation, "Refuel from cargo: 1 jerry can")
		&& std::strstr(confirmation, "8.4 -> 13.7 / 15.9 gal"),
		"refuel confirmation previews its source and clamped result");
	RefuelQuote playerRefuel = BuildRefuelQuote(55, 60, 0, 1);
	Check(CanRefuel(playerRefuel) && playerRefuel.source == kRefuelFromPlayer
		&& playerRefuel.resultLitres == 60,
		"player inventory is the fallback and the result clamps to capacity");
	Check(!CanRefuel(BuildRefuelQuote(60, 60, 1, 1))
		&& !CanRefuel(BuildRefuelQuote(20, 60, 0, 0))
		&& !CanRefuel(BuildRefuelQuote(NAN, 60, 1, 1)),
		"full no-can and invalid refuel quotes fail closed");
	Check(SameRefuelQuote(refuel, refuel)
		&& !SameRefuelQuote(refuel, playerRefuel),
		"refuel confirmation detects a changed transaction");
	Check(VisualFamilyForStyle("bakelite") == kServiceBakelite
		&& VisualFamilyForStyle("CHROME") == kServiceChrome
		&& VisualFamilyForStyle("Utility") == kServiceUtility
		&& VisualFamilyForStyle("holo") == kServiceHolo
		&& VisualFamilyForStyle("unknown") == kServiceBakelite,
		"service visual family follows the configured hud style");
	Check(!std::strcmp(ConfiguredVehicleName("Drive Apocalyptic Buggy"),
		"Apocalyptic Buggy")
		&& !std::strcmp(ConfiguredVehicleName("Ride   Hover Bike"), "Hover Bike")
		&& !ConfiguredVehicleName("Drive")
		&& !ConfiguredVehicleName(nullptr),
		"configured prompt supplies the service-card vehicle name");

	ServiceCardContent card;
	{
		ServiceSnapshot limited = snapshot;
		limited.cargoLimit = 600;
		BuildServiceCardOverview(card, limited, refuel, repair);
		bool cargoRow = false;
		for (std::uint8_t i = 0; i < kServiceCardRowCount; i++)
			cargoRow |= !std::strcmp(card.rowLabel[i], "CARGO")
				&& !std::strcmp(card.rowValue[i], "126 / 600 LB");
		Check(cargoRow, "service card shows used and maximum cargo");
	}
	BuildServiceCardOverview(card, snapshot, refuel, repair);
	Check(!std::strcmp(card.eyebrow, "VEHICLE SERVICE")
		&& !std::strcmp(card.name, "Highwayman")
		&& !std::strcmp(card.classLabel, "ROAD VEHICLE"),
		"service card preserves vehicle identity and class");
	Check(!std::strcmp(card.rowLabel[0], "CONDITION")
		&& !std::strcmp(card.rowValue[0], "68%")
		&& !std::strcmp(card.rowLabel[3], "TYRES")
		&& !std::strcmp(card.rowValue[3], "FLAT: FR")
		&& !std::strcmp(card.rowValue[4], "2 FAULTS")
		&& !std::strcmp(card.rowLabel[5], "EQUIPMENT"),
		"service card maps overview state into stable rows");
	Check(std::strstr(card.footer, "REFUEL: CARGO")
		&& std::strstr(card.footer, "8.4 > 13.7 GAL")
		&& std::strstr(card.footer, "\nREPAIR: CONSUMES 1 CAR REPAIR TOOLS"),
		"service card footer previews both transactions");
	BuildRefuelCardContent(card, snapshot, refuel);
	Check(!std::strcmp(card.eyebrow, "CONFIRM REFUEL")
		&& !std::strcmp(card.rowLabel[0], "SOURCE")
		&& !std::strcmp(card.rowValue[0], "VEHICLE CARGO")
		&& !std::strcmp(card.footer, "CONSUMES 1 JERRY CAN; EXCESS FUEL IS LOST"),
		"refuel card makes its source and consumption explicit");
	BuildRepairCardContent(card, snapshot, repair);
	bool repairCardTotal = false;
	for (std::uint8_t i = 0; i < kServiceCardRowCount; i++) {
		if (!std::strcmp(card.rowLabel[i], "TOTAL")
			&& !std::strcmp(card.rowValue[i], "1 CAR REPAIR TOOLS"))
			repairCardTotal = true;
	}
	Check(repairCardTotal && std::strstr(card.footer, "CONSUMES WHOLE TOOLBOXES")
		&& !std::strcmp(card.eyebrow, "CONFIRM REPAIR"),
		"repair card retains the exact confirmed total");

	ServiceSnapshot motorcycle;
	std::snprintf(motorcycle.name, sizeof(motorcycle.name), "Motorcycle");
	motorcycle.vehicleClass = kMotorcycle;
	motorcycle.conditionPercent = 100;
	motorcycle.fuelAvailable = true;
	motorcycle.fuelGallons = motorcycle.fuelCapacityGallons = 7.9f;
	motorcycle.refuelState = kTankFull;
	motorcycle.tyreLayout = kTwoTyres;
	motorcycle.flatTyres = 4;
	BuildServiceOverview(overview, sizeof(overview), motorcycle);
	Check(std::strstr(overview, "MOTORCYCLE")
		&& std::strstr(overview, "Front OK  Rear FLAT")
		&& std::strstr(overview, "Refuel: Tank full"),
		"two-wheel and tank-full states stay legible");
	actions = BuildServiceActionMap(motorcycle);
	Check(actions.count == 3
		&& actions.action[0] == kServiceMount
		&& actions.action[1] == kServiceRepair
		&& actions.action[2] == kServiceClose,
		"temporarily impossible actions are omitted");

	ServiceSnapshot hover;
	std::snprintf(hover.name, sizeof(hover.name), "Hover Bike");
	hover.vehicleClass = kHoverVehicle;
	hover.conditionPercent = 100;
	hover.fuelAvailable = true;
	hover.fuelGallons = 2;
	hover.fuelCapacityGallons = 8;
	hover.refuelState = kNoJerryCan;
	BuildServiceOverview(overview, sizeof(overview), hover);
	Check(std::strstr(overview, "HOVER VEHICLE")
		&& std::strstr(overview, "Refuel: Need a jerry can")
		&& std::strstr(overview, "Repair: No repairs needed")
		&& !std::strstr(overview, "Cargo:"),
		"capability rows omit fictional cargo and explain unavailable service");
	actions = BuildServiceActionMap(hover);
	Check(actions.count == 2 && actions.action[0] == kServiceMount
		&& actions.action[1] == kServiceClose,
		"drive remains first and close last when optional actions disappear");

	ServiceSnapshot bodyOnly;
	bodyOnly.maxHealth = 100;
	bodyOnly.playerTools = 1;
	bodyOnly.glassShattered = true;
	repair = BuildRepairQuote(bodyOnly);
	actions = BuildServiceActionMap(bodyOnly);
	Check(repair.actionable && repair.toolsRequired == 1
		&& actions.count == 3 && actions.action[1] == kServiceRepair,
		"glass-only damage receives the full-service action with one toolbox");
	bodyOnly.glassShattered = false;
	bodyOnly.hoodState = 2;
	RepairQuote hoodRepair = BuildRepairQuote(bodyOnly);
	Check(hoodRepair.actionable && hoodRepair.toolsRequired == 1
		&& !SameRepairQuote(repair, hoodRepair),
		"hood-only damage is repairable and invalidates a prior quote");
	bodyOnly.hoodState = 0;
	bodyOnly.deadLamps = 3;
	RepairQuote lampRepair = BuildRepairQuote(bodyOnly);
	Check(lampRepair.actionable && lampRepair.toolsRequired == 1
		&& !SameRepairQuote(hoodRepair, lampRepair),
		"shot-out headlamps alone make the repair actionable");
	bodyOnly.deadLamps = 0;
	char confirmationBounded[24];
	std::memset(confirmationBounded, 'x', sizeof(confirmationBounded));
	BuildRepairConfirmation(confirmationBounded, sizeof(confirmationBounded),
		snapshot.name, repair);
	Check(confirmationBounded[sizeof(confirmationBounded) - 1] == '\0',
		"confirmation output remains bounded");
	std::memset(snapshot.name, 'n', sizeof(snapshot.name));
	snapshot.name[sizeof(snapshot.name) - 1] = '\0';
	BuildServiceCardOverview(card, snapshot, refuel, repair);
	Check(card.name[sizeof(card.name) - 1] == '\0'
		&& card.footer[sizeof(card.footer) - 1] == '\0'
		&& card.rowValue[5][sizeof(card.rowValue[5]) - 1] == '\0',
		"service card output remains bounded");

	char overviewBounded[24];
	std::memset(overviewBounded, 'x', sizeof(overviewBounded));
	BuildServiceOverview(overviewBounded, sizeof(overviewBounded), snapshot);
	Check(overviewBounded[sizeof(overviewBounded) - 1] == '\0',
		"overview output remains bounded");

	std::printf("vehicle service policy %s\n", failures ? "failed" : "passed");
	return failures ? 1 : 0;
}
