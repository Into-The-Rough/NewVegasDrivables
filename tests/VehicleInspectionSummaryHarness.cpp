#include "drivables/VehicleInspectionSummary.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <type_traits>

using namespace Drivables::VehicleServicePolicy;
using Drivables::VehicleInspectionSummary::Build;
using Drivables::VehicleInspectionSummary::View;

static_assert(std::is_trivial_v<View> && std::is_standard_layout_v<View>);

static bool Has(const char* text, const char* value)
{
	return std::strstr(text, value) != nullptr;
}

static ServiceSnapshot Healthy()
{
	ServiceSnapshot snapshot;
	snapshot.conditionPercent = 100;
	snapshot.maxHealth = 400;
	return snapshot;
}

static View Summary(const ServiceSnapshot& snapshot, const RefuelQuote& fuel = {}, bool locked = false)
{
	return Build(snapshot, fuel, BuildRepairQuote(snapshot), locked);
}

int main()
{
	auto snapshot = Healthy();
	auto view = Summary(snapshot, BuildRefuelQuote(10, 40, 0, 0));
	assert(Has(view.title, "Ready to drive"));
	assert(Has(view.rows[1], "Petrol: 25%") && Has(view.rows[1], "top-up") && Has(view.rows[1], "jerry can"));
	assert(Has(view.rows[2], "No damage to repair") && !view.highlightRepair);
	assert(!view.highlightRestore && view.highlightRefuel);

	SetText(snapshot.fault, sizeof(snapshot.fault), "Ignition damaged.");
	SetText(snapshot.restoration, sizeof(snapshot.restoration), "Ignition Kit: 0/1 (consumed) (missing)\nRepair 50: too low");
	snapshot.restorationPart = 1;
	snapshot.restorationCount = 1;
	snapshot.restorationRepair = 50;
	view = Summary(snapshot, BuildRefuelQuote(0, 40, 0, 0));
	assert(Has(view.title, "Ignition damaged") && Has(view.rows[0], "Ignition Kit: 0/1"));
	assert(Has(view.rows[0], "missing") && Has(view.rows[0], "Repair 50: too low"));
	assert(view.highlightRestore && !Has(view.title, "Ready"));
	SetText(snapshot.restoration, sizeof(snapshot.restoration), "Ignition Kit: 1/1 (consumed)\nRepair 50: met");
	snapshot.canRestore = true;
	view = Summary(snapshot);
	assert(Has(view.rows[0], "1/1") && Has(view.rows[0], "Repair 50: met") && view.highlightRestore);
	snapshot.restorationPart = snapshot.restorationCount = 0;
	SetText(snapshot.restoration, sizeof(snapshot.restoration), "Repair 50 (requirements not met)");
	view = Summary(snapshot);
	assert(Has(view.rows[0], "Repair 50") && !Has(view.rows[0], "component"));

	snapshot = Healthy();
	RefuelQuote fuels[] = {BuildRefuelQuote(0, 40, 0, 0), BuildChargeQuote(0, 40, 0, 0, 0, 0),
		BuildRefuelQuote(0, 40, 0, 0, true), BuildFlamerQuote(0, 40, 0, 0, 0, 0)};
	const char* needs[] = {"jerry can", "Energy Cells or Microfusion Cells", "Reactor Coolant", "Flamer Fuel"};
	for (unsigned i = 0; i < 4; ++i) {
		view = Summary(snapshot, fuels[i]);
		assert(Has(view.title, "required") && view.highlightRefuel);
		assert(Has(view.rows[1], needs[i]) && !Has(view.rows[1], "top-up"));
	}
	view = Summary(snapshot, BuildChargeQuote(2, 40, 0, 3, 99, 0));
	assert(Has(view.rows[1], "3 Microfusion Cells from cargo"));
	view = Summary(snapshot, BuildChargeQuote(2, 40, 0, 0, 4, 0));
	assert(Has(view.rows[1], "4 Energy Cells from player inventory"));
	view = Summary(snapshot, BuildFlamerQuote(0, 40, 0, 5, 99, 0));
	assert(Has(view.rows[1], "5 Homemade Flamer Fuel from cargo"));
	view = Summary(snapshot, BuildRefuelQuote(0, 40, 1, 0, true));
	assert(Has(view.rows[1], "Top up coolant: 1 Reactor Coolant can from cargo"));
	view = Summary(snapshot, BuildRefuelQuote(40, 40, 3, 3));
	assert(!view.highlightRefuel && Has(view.rows[1], "full") && Has(view.title, "Ready"));

	view = Summary(snapshot, {}, true);
	assert(Has(view.title, "Locked") && !Has(view.title, "Ready"));
	SetText(snapshot.fault, sizeof(snapshot.fault), "Locked");
	view = Summary(snapshot, {}, true);
	assert(std::strcmp(view.title, "Locked") == 0 && !view.highlightRestore);
	snapshot = Healthy();
	snapshot.missingHealth = 200;
	snapshot.conditionPercent = 50;
	view = Summary(snapshot, BuildRefuelQuote(10, 40, 0, 0));
	assert(Has(view.title, "Ready") && view.highlightRepair);
	assert(Has(view.rows[2], "Body condition: 50%") && Has(view.rows[2], "Optional repair"));
	assert(Has(view.rows[2], "Car Repair Tools") && Has(view.rows[2], "2 needed for full repair"));
	snapshot.cargoTools = 1;
	snapshot.playerTools = 1;
	view = Summary(snapshot);
	assert(Has(view.rows[2], "1 cargo, 1 carried") && Has(view.rows[2], "Full repair"));
	snapshot.playerTools = 0;
	view = Summary(snapshot);
	assert(Has(view.rows[2], "Partial repair") && Has(view.title, "Ready"));
	snapshot.missingHealth = snapshot.maxHealth;
	snapshot.conditionPercent = 0;
	view = Summary(snapshot);
	assert(Has(view.title, "Wrecked") && !Has(view.rows[2], "Optional"));
	snapshot.missingHealth = snapshot.maxHealth - 0.1f;
	view = Summary(snapshot);
	assert(!Has(view.title, "Wrecked") && Has(view.title, "Ready"));
	snapshot = Healthy();
	snapshot.flatTyres = 1;
	view = Summary(snapshot);
	assert(view.highlightRepair && Has(view.title, "Ready") && Has(view.rows[2], "Car Repair Tools"));
	snapshot = Healthy();
	view = Summary(snapshot);
	assert(Has(view.rows[1], "No fuel or charge required") && !view.highlightRefuel);

	snapshot = Healthy();
	SetText(snapshot.fault, sizeof(snapshot.fault), "Engine seized. Repair 100 required.");
	SetText(snapshot.restoration, sizeof(snapshot.restoration), "Repair 100 (requirements not met)");
	snapshot.restorationRepair = 100;
	view = Summary(snapshot, BuildRefuelQuote(0, 40, 0, 0));
	assert(std::strcmp(view.title, "Engine seized") == 0);
	assert(std::strcmp(view.rows[0], "Repair 100 (requirements not met)") == 0);
	assert(Has(view.rows[1], "Petrol: 0%") && Has(view.rows[1], "jerry can"));
	assert(std::strcmp(view.rows[2], "Body condition: 100%. No damage to repair.") == 0);
	assert(view.highlightRestore && view.highlightRefuel && !view.highlightRepair);
	snapshot.restoration[0] = 0;
	snapshot.restorationRepair = 0;
	view = Summary(snapshot);
	assert(std::strcmp(view.title, "Engine seized") == 0 && std::strcmp(view.rows[0], "Repair 100 required.") == 0);

	std::memset(snapshot.fault, 'F', sizeof(snapshot.fault));
	std::memset(snapshot.restoration, 'R', sizeof(snapshot.restoration));
	view = Summary(snapshot, {}, true);
	assert(std::memchr(view.title, 0, sizeof(view.title)));
	for (const auto& row : view.rows) assert(std::memchr(row, 0, sizeof(row)));
	assert(Has(view.rows[0], "Unlock") && Has(view.rows[0], "RRRR"));
	std::puts("Inspection summary: restoration, fuel types/sources, healthy Khan, locks, repair tools, wreck distinction and bounded strings passed");
}
