#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "KitShop.h"
#include "InventoryPayment.h"
#include "RideApi.h"
#include "Log.h"
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace Drivables::KitShop {
	constexpr UInt32 kCaps = 0xF, kMetal = 0x31944;
	static float s_scale = 1;
	static bool s_free = false;

	void Configure(const char* path)
	{
		char text[32];
		GetPrivateProfileStringA("DEFAULT", "fPriceMultiplier", "1", text, sizeof(text), path);
		char* end = nullptr;
		float scale = strtof(text, &end);
		s_scale = !*end && scale >= 0.1f && scale <= 10 ? scale : 1;
		s_free = GetPrivateProfileIntA("DEFAULT", "bFreeCustomisation", 0, path) == 1;
	}

	static Cost BasePrice(const char* key)
	{
		if (*key == '@') return {750};
		if (!strcmp(key, "plate")) return {250};
		if (!strcmp(key, "tint")) return {1000};
		if (!strcmp(key, "sidepipes") || !strcmp(key, "stacks")) return {1500, 2, 25};
		if (!strcmp(key, "glass")) return {2000, 2, 30};
		if (!strcmp(key, "mooncaps") || !strcmp(key, "whitewalls") || !strcmp(key, "skulls")
			|| !strcmp(key, "meathooks") || !strcmp(key, "martyr") || !strcmp(key, "trophies")) return {1500};
		if (!strcmp(key, "grinder") || !strcmp(key, "saws") || !strcmp(key, "scythes")) return {7500, 8, 50};
		if (!strcmp(key, "gun") || !strcmp(key, "guns")) return {10000, 10, 60};
		if (!strcmp(key, "flamers") || !strcmp(key, "sideflames") || !strcmp(key, "afterburner")) return {12500, 12, 65};
		if (!strcmp(key, "flameturret")) return {15000, 15, 70};
		if (!strcmp(key, "cannon")) return {20000, 20, 80};
		return {3500, 5, 40};
	}

	Cost Price(const char* key)
	{
		if (s_free) return {};
		Cost price = BasePrice(key);
		price.caps = (int)std::round(price.caps * s_scale);
		return price;
	}

	void Basket::Add(const char* key, Cost price)
	{
		auto& item = items[count++];
		strncpy_s(item.key, key, _TRUNCATE);
		item.paid = price.caps;
		total.caps += price.caps;
		total.scrap += price.scrap;
		if (price.repair > total.repair) total.repair = price.repair;
	}

	Cost Balance()
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player) return {};
		float repair = player->avOwner.GetActorValue(kAVCode_Repair);
		return {RefItemCount(player, LookupForm(kCaps)), RefItemCount(player, LookupForm(kMetal)),
			repair > 100 ? 100 : repair > 0 ? (int)repair
											: 0};
	}

	const char* Shortage(Cost need, Cost have)
	{
		if (have.repair < need.repair) return "REPAIR TOO LOW";
		if (have.scrap < need.scrap) return "NEED MORE SCRAP METAL";
		if (have.caps < need.caps) return "NEED MORE CAPS";
		return nullptr;
	}

	const char* Buy(TESObjectREFR* vehicle, const Basket& basket, bool (*current)())
	{
		VehicleReference car(vehicle), player(PlayerCharacter::GetSingleton());
		auto valid = [&]() {
			auto* buyer = PlayerCharacter::GetSingleton();
			return current() && car.Get() && buyer && player.Get() == buyer
				&& !VehicleWrecked(car.id);
		};
		if (!valid()) return "VEHICLE UNAVAILABLE";
		if (!KitFits::Room(car.id, basket.count)) return "KIT STORAGE FULL";
		if (const char* reason = Shortage(basket.total, Balance())) return reason;
		InventoryPayment caps{kCaps, basket.total.caps}, metal{kMetal, basket.total.scrap};
		if (!valid() || !caps.Take(player) || !valid() || !metal.Take(player) || !valid()
			|| (basket.total.repair && !(PlayerCharacter::GetSingleton()->avOwner.GetActorValue(kAVCode_Repair) >= basket.total.repair))
			|| !KitFits::Record(car.id, basket.items, basket.count)) {
			metal.Restore(player);
			caps.Restore(player);
			Log("kit shop: %08X cancelled, caps delta %d scrap delta %d", car.id, caps.taken, metal.taken);
			return "PURCHASE CANCELLED";
		}
		Log("kit shop: %08X %u new parts, %d caps %d scrap", car.id, basket.count, caps.taken, metal.taken);
		return nullptr;
	}

	void PaySalvage(UInt32 caps)
	{
		auto* player = PlayerCharacter::GetSingleton();
		auto* item = LookupForm(kCaps);
		if (caps && player && item) player->AddItem(item, nullptr, caps);
	}
}
