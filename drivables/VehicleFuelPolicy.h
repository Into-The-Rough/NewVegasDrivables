#pragma once

#include <cmath>
#include <cstdint>
#include <limits>

namespace Drivables::VehicleFuelPolicy
{
	constexpr std::uint32_t kEnergyCell = 0x00020772;
	constexpr std::uint32_t kMicrofusionCell = 0x00004485;
	constexpr std::uint32_t kJerryCanLocal = 0x000AE2;
	constexpr std::uint32_t kReactorCoolantLocal = 0x000C9F;
	constexpr std::uint32_t kFlamerFuel = 0x00029371; //AmmoFlamerFuel
	constexpr std::uint32_t kHomemadeFlamerFuel = 0x00166F62; //AmmoFlamerFuelHomemade
	constexpr float kCanLitres = 20.0f;
	constexpr float kBoostMultiplier = 1.5f;
	constexpr float kCriticalLeakSeconds = 180.0f;
	constexpr float kCoolantSeconds = 10800.0f;
	constexpr float kCoolantLeakSeconds = 600.0f;
	constexpr float kCoolantCriticalPct = 10.0f;

	enum RefuelSource : std::uint8_t
	{
		kNoRefuelSource,
		kRefuelFromCargo,
		kRefuelFromPlayer
	};

	struct RefuelQuote
	{
		bool systemAvailable = false;
		bool tankFull = false;
		bool cells = false;
		bool coolant = false;
		bool flamer = false;
		RefuelSource source = kNoRefuelSource;
		std::uint32_t item = 0;
		int count = 0;
		//the save field stores litres, charge or coolant units according to the profile
		float currentLitres = 0;
		float resultLitres = 0;
		float capacityLitres = 0;
	};

	inline RefuelQuote EmptyQuote(float current, float capacity, bool cells)
	{
		RefuelQuote quote;
		quote.cells = cells;
		if (!std::isfinite(current) || !std::isfinite(capacity) || capacity <= 0) return quote;
		quote.systemAvailable = true;
		quote.capacityLitres = capacity;
		quote.currentLitres = current < 0 ? 0 : current > capacity ? capacity : current;
		quote.resultLitres = quote.currentLitres;
		quote.tankFull = quote.currentLitres >= capacity - 0.0001f;
		return quote;
	}

	inline RefuelQuote BuildRefuelQuote(float current, float capacity, int cargoCans, int playerCans, bool coolant = false)
	{
		auto quote = EmptyQuote(current, capacity, false);
		quote.coolant = coolant;
		if (!quote.systemAvailable || quote.tankFull) return quote;
		const float perCan = coolant ? capacity * 0.25f : kCanLitres;
		double missing = double(capacity) - quote.currentLitres;
		int available = cargoCans > 0 ? cargoCans : playerCans;
		if (available > 0) {
			double needed = std::ceil(missing / perCan);
			quote.count = needed < available ? int(needed) : available;
			quote.source = cargoCans > 0 ? kRefuelFromCargo : kRefuelFromPlayer;
			quote.resultLitres = float(std::fmin(double(capacity),
				double(quote.currentLitres) + double(quote.count) * perCan));
		}
		return quote;
	}

	inline RefuelQuote BuildChargeQuote(float current, float capacity,
		int cargoEnergy, int cargoMicrofusion, int playerEnergy, int playerMicrofusion)
	{
		auto quote = EmptyQuote(current, capacity, true);
		if (!quote.systemAvailable || quote.tankFull) return quote;
		const int available[] = { cargoEnergy, cargoMicrofusion, playerEnergy, playerMicrofusion };
		for (unsigned i = 0; i < 4; ++i) {
			if (available[i] <= 0) continue;
			const bool microfusion = (i & 1) != 0;
			const float charge = microfusion ? 2.0f : 1.0f;
			double needed = std::ceil((double(capacity) - quote.currentLitres) / charge);
			quote.count = needed < available[i] ? int(needed) : available[i];
			quote.item = microfusion ? kMicrofusionCell : kEnergyCell;
			quote.source = i < 2 ? kRefuelFromCargo : kRefuelFromPlayer;
			quote.resultLitres = float(std::fmin(double(capacity),
				double(quote.currentLitres) + double(quote.count) * charge));
			break;
		}
		return quote;
	}

	//a burner's tank holds flamer fuel a round at a time, refilled from either kind of round
	inline RefuelQuote BuildFlamerQuote(float current, float capacity,
		int cargoFuel, int cargoHomemade, int playerFuel, int playerHomemade)
	{
		auto quote = EmptyQuote(current, capacity, false);
		quote.flamer = true;
		if (!quote.systemAvailable || quote.tankFull) return quote;
		const int available[] = {cargoFuel, cargoHomemade, playerFuel, playerHomemade};
		for (unsigned i = 0; i < 4; ++i) {
			if (available[i] <= 0) continue;
			double needed = std::ceil(double(capacity) - quote.currentLitres);
			quote.count = needed < available[i] ? int(needed) : available[i];
			quote.item = (i & 1) ? kHomemadeFlamerFuel : kFlamerFuel;
			quote.source = i < 2 ? kRefuelFromCargo : kRefuelFromPlayer;
			quote.resultLitres = float(std::fmin(double(capacity), double(quote.currentLitres) + quote.count));
			break;
		}
		return quote;
	}

	inline bool CanRefuel(const RefuelQuote& quote)
	{
		return quote.systemAvailable && !quote.tankFull
			&& quote.source != kNoRefuelSource && quote.resultLitres > quote.currentLitres;
	}

	inline bool SameRefuelQuote(const RefuelQuote& a, const RefuelQuote& b)
	{
		return a.systemAvailable == b.systemAvailable && a.cells == b.cells && a.coolant == b.coolant && a.flamer == b.flamer
			&& a.tankFull == b.tankFull && a.source == b.source
			&& a.item == b.item && a.count == b.count
			&& std::fabs(a.currentLitres - b.currentLitres) < 0.0001f
			&& std::fabs(a.resultLitres - b.resultLitres) < 0.0001f
			&& std::fabs(a.capacityLitres - b.capacityLitres) < 0.0001f;
	}

	inline const char* ItemName(const RefuelQuote& quote)
	{
		if (quote.coolant) return quote.count == 1 ? "Reactor Coolant can" : "Reactor Coolant cans";
		if (quote.flamer) return quote.item == kHomemadeFlamerFuel ? "Homemade Flamer Fuel" : "Flamer Fuel";
		return !quote.cells ? (quote.count == 1 ? "jerry can" : "jerry cans")
			: quote.item == kMicrofusionCell ? "Microfusion Cells" : "Energy Cells";
	}

	inline const char* SourceName(const RefuelQuote& quote)
	{
		return quote.source == kRefuelFromCargo ? "cargo" : "player inventory";
	}

	inline const char* ActionName(bool cells, bool coolant)
	{
		return coolant ? "Top up coolant" : cells ? "Recharge" : "Refuel";
	}

	inline const char* FullMessage(bool cells, bool coolant, bool flamer = false)
	{
		return coolant ? "Coolant is full." : cells ? "Fully charged."
			: flamer                                ? "The burner tanks are full."
													: "The tank is full.";
	}

	inline const char* MissingMessage(bool cells, bool coolant, bool flamer = false)
	{
		return coolant ? "You need Reactor Coolant." : cells ? "You need Energy Cells or Microfusion Cells."
			: flamer                                         ? "You need Flamer Fuel."
															 : "You need a jerry can.";
	}

	inline float Percent(float current, float capacity)
	{
		return capacity > 0 ? current * 100.0f / capacity : 0;
	}

	inline float Consumption(float rpm, float base, bool boost, float dt, bool critical, bool cells, float capacity)
	{
		return rpm / 120.0f * base * (boost ? kBoostMultiplier : 1.0f) / 1000.0f * dt
			+ (critical && !cells ? capacity / kCriticalLeakSeconds * dt : 0);
	}

	//the pilot light burns its tank a round every so many minutes, the burner's own draw comes on top
	inline float PilotConsumption(float roundsPerMinute, float dt) { return roundsPerMinute / 60.0f * dt; }

	//the pile never runs down, the perished loop seeps in proportion to lost hull condition and gushes when critical
	inline float CoolantConsumption(float capacity, float dt, float healthPct)
	{
		float worn = 1.0f - healthPct / 100.0f;
		if (worn < 0) worn = 0;
		else if (worn > 1) worn = 1;
		return capacity * (worn / kCoolantSeconds + (healthPct < kCoolantCriticalPct ? 1.0f / kCoolantLeakSeconds : 0)) * dt;
	}
}
