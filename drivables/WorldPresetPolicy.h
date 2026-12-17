#pragma once

//the WORLD tab's presets: what each one turns on, and which of them the current switches amount to. no engine types
namespace WorldPresetPolicy {
	//road traffic as one scale: off, then the three densities
	enum RoadLevel : unsigned {
		kTrafficOff,
		kTrafficQuiet,
		kTrafficNormal,
		kTrafficBusy,
		kTrafficLevels
	};

	//the rides choice, in the order Traffic::Rides counts it
	enum Rides : unsigned {
		kRidesAll,
		kRidesHorses,
		kRidesNoHorses,
		kRidesCount
	};

	//which hostile encounters are on: none, every one, or some
	enum Hostile : unsigned {
		kHostileNone,
		kHostileAll,
		kHostileOther
	};

	struct Preset {
		const char* name;
		unsigned traffic, rides;
		bool journeys, travellers, wildHorses, carts, finds, sites;
		Hostile hostile;
		bool fuel, feed, deliveries;
	};

	inline constexpr Preset kPresets[] = {
		{"EVERYTHING", kTrafficNormal, kRidesAll, true, true, true, true, true, true, kHostileAll, true, true, true},
		{"MOUNTS ONLY", kTrafficOff, kRidesHorses, false, false, true, true, false, false, kHostileNone, false, true, false},
	};
	constexpr unsigned kPresetCount = sizeof kPresets / sizeof *kPresets, kCustom = kPresetCount;

	//the switches as they stand, lists as how many of their rows are on
	struct Content {
		unsigned traffic = kTrafficNormal, rides = kRidesAll;
		bool mountsOnly = false;
		bool journeys = true, travellers = true, wildHorses = true, finds = true, sites = true, feed = true, deliveries = true;
		unsigned cartsOn = 0, carts = 0, findsOn = 0, findsOf = 0, fuelOn = 0, fuelOf = 0;
		Hostile hostile = kHostileAll;
	};

	constexpr bool Matches(const Content& content, const Preset& preset)
	{
		//with nobody on the roads the rides choice shows nowhere
		if (content.traffic != preset.traffic || (preset.traffic != kTrafficOff && content.rides != preset.rides)) return false;
		if (content.mountsOnly != !preset.finds || content.journeys != preset.journeys || content.travellers != preset.travellers || content.wildHorses != preset.wildHorses
			|| content.finds != preset.finds || content.sites != preset.sites || content.feed != preset.feed
			|| content.deliveries != preset.deliveries)
			return false;
		if (content.cartsOn != (preset.carts ? content.carts : 0)) return false;
		//a preset that places vehicles places all of them, one that places none leaves the single choices alone
		if (preset.finds && content.findsOn != content.findsOf) return false;
		if (content.fuelOn != (preset.fuel ? content.fuelOf : 0)) return false;
		return content.hostile == preset.hostile;
	}

	constexpr unsigned Current(const Content& content)
	{
		for (unsigned i = 0; i < kPresetCount; ++i)
			if (Matches(content, kPresets[i])) return i;
		return kCustom;
	}

	//the content a preset leaves behind when applied over what stands
	constexpr Content Applied(Content content, const Preset& preset)
	{
		content.traffic = preset.traffic;
		if (preset.traffic != kTrafficOff) content.rides = preset.rides;
		content.journeys = preset.journeys;
		content.travellers = preset.travellers;
		content.wildHorses = preset.wildHorses;
		content.finds = preset.finds;
		content.mountsOnly = !preset.finds;
		content.sites = preset.sites;
		content.feed = preset.feed;
		content.deliveries = preset.deliveries;
		content.cartsOn = preset.carts ? content.carts : 0;
		if (preset.finds) content.findsOn = content.findsOf;
		content.fuelOn = preset.fuel ? content.fuelOf : 0;
		content.hostile = preset.hostile;
		return content;
	}
}
