#include "../drivables/VehicleServicePolicy.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

using namespace Drivables::VehicleFuelPolicy;

int main()
{
	auto energy = BuildChargeQuote(0, 200, 0, 0, 500, 0);
	auto microfusion = BuildChargeQuote(0, 200, 0, 0, 0, 500);
	assert(energy.item == kEnergyCell && energy.count == 200 && energy.resultLitres == 200);
	assert(microfusion.item == kMicrofusionCell && microfusion.count == 100 && microfusion.resultLitres == 200);
	assert(BuildChargeQuote(0, 200, 0, 0, 1, 0).resultLitres == 1);
	assert(BuildChargeQuote(0, 200, 0, 0, 0, 1).resultLitres == 2);
	auto cargo = BuildChargeQuote(0, 200, 0, 4, 100, 0);
	assert(cargo.source == kRefuelFromCargo && cargo.item == kMicrofusionCell && cargo.count == 4 && cargo.resultLitres == 8);
	auto both = BuildChargeQuote(0, 200, 3, 4, 100, 100);
	assert(both.item == kEnergyCell && both.count == 3 && both.source == kRefuelFromCargo);
	assert(BuildChargeQuote(198, 200, 0, 0, 50, 0).count == 2);
	auto last = BuildChargeQuote(199.75f, 200, 0, 0, 0, 50);
	assert(last.count == 1 && last.resultLitres == 200);
	assert(!CanRefuel(BuildChargeQuote(200, 200, 50, 50, 50, 50)));
	assert(!CanRefuel(BuildChargeQuote(10, 200, 0, 0, 0, 0)));
	assert(!CanRefuel(BuildChargeQuote(NAN, 200, 10, 10, 10, 10)));
	assert(!CanRefuel(BuildChargeQuote(0, 0, 10, 10, 10, 10)));
	assert(!CanRefuel(BuildChargeQuote(0, INFINITY, 10, 10, 10, 10)));
	assert(!SameRefuelQuote(energy, microfusion));
	auto changed = energy; changed.count--;
	assert(!SameRefuelQuote(energy, changed));
	changed = energy; changed.source = kRefuelFromCargo;
	assert(!SameRefuelQuote(energy, changed));
	auto liquid = BuildRefuelQuote(40, 60, 1, 0);
	assert(!liquid.cells && liquid.count == 1 && liquid.resultLitres == 60);
	auto bomber = BuildRefuelQuote(0, 260, 30, 0);
	assert(bomber.count == 13 && bomber.resultLitres == 260);
	auto partial = BuildRefuelQuote(0, 260, 0, 4);
	assert(partial.source == kRefuelFromPlayer && partial.count == 4 && partial.resultLitres == 80);
	auto preferred = BuildRefuelQuote(0, 260, 2, 20);
	assert(preferred.source == kRefuelFromCargo && preferred.count == 2 && preferred.resultLitres == 40);
	auto lastCan = BuildRefuelQuote(29, 30, 0, 10);
	assert(lastCan.count == 1 && lastCan.resultLitres == 30);
	assert(BuildRefuelQuote(0, 30, 10, 0).count == 2);
	assert(BuildRefuelQuote(0, 150, 10, 0).count == 8);
	assert(!CanRefuel(BuildRefuelQuote(260, 260, 13, 0)));
	assert(!CanRefuel(BuildRefuelQuote(0, 260, -1, -1)));
	changed = bomber; changed.count--;
	assert(!SameRefuelQuote(bomber, changed));
	assert(std::fabs(Consumption(3000, 2.25f, false, 60, false, true, 200) - 3.375f) < 0.001f);
	assert(std::fabs(Consumption(7000, 1.5f, false, 60, false, true, 200) - 5.25f) < 0.001f);
	assert(Consumption(3000, 3, false, 60, true, true, 200) == Consumption(3000, 3, false, 60, false, true, 200));
	for (float capacity : {30.0f, 60.0f, 120.0f, 260.0f})
		assert(std::fabs(Consumption(0, 0, false, 180, true, false, capacity) - capacity) < 0.001f);
	float normal = Consumption(3000, 3, false, 60, false, true, 200);
	assert(Consumption(3000, 3, true, 60, false, true, 200) == normal * 1.5f);
	using namespace Drivables::VehicleServicePolicy;
	char text[768];
	BuildRefuelConfirmation(text, sizeof(text), "Highwayman", microfusion);
	assert(std::strstr(text, "100 Microfusion Cells") && std::strstr(text, "100.0%"));
	assert(!std::strstr(text, "gal") && !std::strstr(text, "jerry"));
	ServiceSnapshot snapshot;
	snapshot.fuelAvailable = snapshot.fuelCells = true;
	snapshot.fuelGallons = 50; snapshot.fuelCapacityGallons = 100;
	snapshot.refuelState = kNoJerryCan;
	BuildServiceOverview(text, sizeof(text), snapshot);
	assert(std::strstr(text, "Charge: 50.0%") && std::strstr(text, "Energy Cells or Microfusion Cells"));
	assert(!std::strstr(text, "gal"));
	ServiceCardContent card;
	BuildRefuelCardContent(card, snapshot, microfusion);
	assert(!std::strcmp(card.eyebrow, "CONFIRM RECHARGE"));
	assert(std::strstr(card.footer, "100 Microfusion Cells"));
	BuildRefuelConfirmation(text, sizeof(text), "B-29", bomber);
	assert(std::strstr(text, "13 jerry cans") && std::strstr(text, "Excess fuel from the last can is lost"));
	BuildRefuelCardContent(card, snapshot, bomber);
	assert(std::strstr(card.footer, "13 JERRY CANS") && std::strstr(card.footer, "EXCESS FUEL IS LOST"));
	auto coolant = BuildRefuelQuote(0, 100, 0, 10, true);
	assert(coolant.coolant && !coolant.cells && coolant.count == 4 && coolant.resultLitres == 100);
	assert(BuildRefuelQuote(0, 100, 0, 1, true).resultLitres == 25);
	assert(BuildRefuelQuote(90, 100, 0, 5, true).count == 1);
	assert(BuildRefuelQuote(90, 100, 0, 5, true).resultLitres == 100);
	assert(BuildRefuelQuote(0, 100, 2, 5, true).resultLitres == 50);
	assert(!CanRefuel(BuildRefuelQuote(100, 100, 4, 4, true)));
	assert(!CanRefuel(BuildRefuelQuote(0, 100, 0, 0, true)));
	changed = coolant; changed.coolant = false;
	assert(!SameRefuelQuote(coolant, changed));
	assert(CoolantConsumption(100, 10800, 100) == 0);
	assert(std::fabs(CoolantConsumption(100, 10800, 50) - 50) < 0.001f);
	assert(std::fabs(CoolantConsumption(100, 2700, 20) - 20) < 0.001f);
	assert(std::fabs(CoolantConsumption(100, 600, 5) - (100 + 100 * 600 * 0.95f / 10800)) < 0.01f);
	assert(std::fabs(CoolantConsumption(100, 600, 10) - 100 * 600 * 0.9f / 10800) < 0.01f);
	assert(CoolantConsumption(100, 0, 5) == 0);
	BuildRefuelConfirmation(text, sizeof(text), "Corvega", coolant);
	assert(std::strstr(text, "4 Reactor Coolant cans") && std::strstr(text, "100.0%") && std::strstr(text, "Excess coolant"));
	assert(!std::strstr(text, "gal") && !std::strstr(text, "jerry"));
	snapshot.fuelCells = false; snapshot.reactorCoolant = true;
	BuildServiceOverview(text, sizeof(text), snapshot);
	assert(std::strstr(text, "Coolant: 50.0%") && std::strstr(text, "Need Reactor Coolant"));
	assert(!std::strstr(text, "gal") && !std::strstr(text, "Charge"));
	BuildRefuelCardContent(card, snapshot, coolant);
	assert(!std::strcmp(card.eyebrow, "CONFIRM COOLANT TOP-UP"));
	assert(std::strstr(card.footer, "4 Reactor Coolant cans") && std::strstr(card.footer, "EXCESS COOLANT IS LOST"));
	BuildServiceCardOverview(card, snapshot, coolant, RepairQuote());
	assert(std::strstr(card.footer, "TOP UP: 4 Reactor Coolant cans"));
	assert(!std::strcmp(card.rowLabel[1], "COOLANT"));
	std::puts("vehicle fuel passed: cell ratio, bulk cans, partial stacks, whole-can consumption, source priority, stale quotes, 1.5x boost, proportional leaks and UI totals");
}
