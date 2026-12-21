#pragma once

#include "KitFits.h"
#include "HungParts.h"

class TESObjectREFR;

namespace Drivables::KitShop {
	struct Cost {
		int caps = 0, scrap = 0, repair = 0;
	};

	struct Basket {
		KitFits::Purchase items[HungParts::kOptions + 1];
		unsigned count = 0;
		Cost total;
		void Add(const char* key, Cost price);
	};

	void ApplyConfig(float scale, bool free);
	Cost Price(const char* key);
	Cost Balance();
	const char* Shortage(Cost need, Cost have);
	const char* Buy(TESObjectREFR* vehicle, const Basket& basket, bool (*current)());
	void PaySalvage(UInt32 caps);
}
