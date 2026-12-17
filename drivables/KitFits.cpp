#include "nvse/GameAPI.h"
#include "nvse/PluginAPI.h"
#include "KitFits.h"
#include "HungParts.h"
#include "OneBody.h"
#include "Log.h"
#include <algorithm>
#include <cstring>
#include <vector>

namespace Drivables::KitFits {
	constexpr unsigned kVersion = 4;
	constexpr unsigned kPurchases = 64;

	struct Car {
		UInt32 vehicle = 0;
		Wear wear = {};
		bool listed = false;
		bool plated = false;
		char parts[kListChars] = "";
		char plate[kPlateChars + 1] = "";
		//weapon parts the player has put on the boost control, and on the fire control
		char boost[kListChars] = "";
		char fire[kListChars] = "";
		char horn[kHornChars + 1] = "";
		std::vector<Purchase> purchases = {};
	};

	static std::vector<Car> s_cars, s_beforeLoad;
	static bool s_loading = false;

	static auto Lower(UInt32 vehicle)
	{
		return std::lower_bound(s_cars.begin(), s_cars.end(), vehicle,
			[](const Car& car, UInt32 id) { return car.vehicle < id; });
	}

	static Car* Find(UInt32 vehicle)
	{
		auto it = Lower(vehicle);
		return it != s_cars.end() && it->vehicle == vehicle ? &*it : nullptr;
	}

	Wear Condition(UInt32 vehicle, UInt32 base)
	{
		Car* car = Find(vehicle);
		return car && car->wear.base == base ? car->wear : Wear{};
	}

	void SetCondition(UInt32 vehicle, Wear wear)
	{
		if (Car* car = Find(vehicle)) car->wear = wear;
	}

	static Car* Own(UInt32 vehicle)
	{
		if (!vehicle) return nullptr;
		auto it = Lower(vehicle);
		if (it != s_cars.end() && it->vehicle == vehicle) return &*it;
		if (s_cars.size() >= kCars) return nullptr;
		return &*s_cars.insert(it, Car{vehicle});
	}

	static void Prune(UInt32 vehicle)
	{
		auto it = Lower(vehicle);
		if (it == s_cars.end() || it->vehicle != vehicle || it->listed || it->plated || it->boost[0] || it->fire[0] || it->horn[0] || !it->purchases.empty()) return;
		s_cars.erase(it);
	}

	static const char* Entry(const char* list, const char* name)
	{
		size_t length = strlen(name);
		for (const char* at = list; length && (at = strstr(at, name)) != nullptr; at += length)
			if ((at == list || at[-1] == ',') && (!at[length] || at[length] == ',')) return at;
		return nullptr;
	}

	static bool Has(const Car& car, const char* key)
	{
		for (const auto& item : car.purchases)
			if (!strcmp(key, item.key)) return true;
		return false;
	}

	bool Owned(UInt32 vehicle, const char* key)
	{
		const Car* car = Find(vehicle);
		return car && Has(*car, key);
	}

	bool Room(UInt32 vehicle, unsigned count)
	{
		if (s_loading || !vehicle || count > kPurchases) return false;
		const Car* car = Find(vehicle);
		return car ? car->purchases.size() + count <= kPurchases : s_cars.size() < kCars;
	}

	bool Record(UInt32 vehicle, const Purchase* items, unsigned count)
	{
		if (!Room(vehicle, count)) return false;
		for (unsigned i = 0; i < count; ++i) {
			if (!items[i].key[0] || items[i].paid > kMaxPrice || Owned(vehicle, items[i].key)) return false;
			for (unsigned j = 0; j < i; ++j)
				if (!strcmp(items[i].key, items[j].key)) return false;
		}
		if (count) {
			auto& bought = Own(vehicle)->purchases;
			bought.insert(bought.end(), items, items + count);
		}
		return true;
	}

	UInt32 Salvage(UInt32 vehicle)
	{
		const Car* car = Find(vehicle);
		if (!car) return 0;
		UInt32 value = 0;
		for (const auto& item : car->purchases) {
			bool fitted = item.key[0] == '@' ? !strcmp(item.key + 1, car->horn) : car->listed && Entry(car->parts, item.key);
			if (fitted) value += item.paid;
		}
		return value / 4;
	}

	static void Take(char* list, const char* name)
	{
		const char* found = Entry(list, name);
		if (!found) return;
		char* at = list + (found - list);
		size_t length = strlen(name);
		//the comma after the name goes with it, or the one before the last name
		if (at[length] == ',') ++length;
		else if (at != list) {
			--at;
			++length;
		}
		memmove(at, at + length, strlen(at + length) + 1);
	}

	static void Put(char* list, const char* name)
	{
		if (Entry(list, name) || strlen(list) + strlen(name) + 2 > kListChars) return;
		if (list[0]) strcat_s(list, kListChars, ",");
		strcat_s(list, kListChars, name);
	}

	const char* Parts(UInt32 vehicle)
	{
		Car* car = Find(vehicle);
		return car && car->listed ? car->parts : nullptr;
	}

	float DamageScale(UInt32 vehicle)
	{
		const char* parts = Parts(vehicle);
		if (!parts) return 1.0f;
		bool slats = Entry(parts, "slats") != nullptr;
		bool guard = Entry(parts, "pushbar") || Entry(parts, "plough") || Entry(parts, "ram");
		return slats && guard ? 0.85f : slats ? 0.9f
			: guard                           ? 0.95f
											  : 1.0f;
	}

	void SetParts(UInt32 vehicle, const char* list)
	{
		Car* car = list ? Own(vehicle) : Find(vehicle);
		if (!car) return;
		if (!list) car->wear = {};
		car->listed = list != nullptr;
		strncpy_s(car->parts, list ? list : "", _TRUNCATE);
		Prune(vehicle);
	}

	const char* Plate(UInt32 vehicle)
	{
		Car* car = Find(vehicle);
		return car && car->plated ? car->plate : nullptr;
	}

	void SetPlate(UInt32 vehicle, const char* text)
	{
		Car* car = text ? Own(vehicle) : Find(vehicle);
		if (!car) return;
		car->plated = text != nullptr;
		strncpy_s(car->plate, text ? text : "", _TRUNCATE);
		Prune(vehicle);
	}

	int OnBoost(UInt32 vehicle, const char* part)
	{
		Car* car = Find(vehicle);
		if (!car) return -1;
		return Entry(car->boost, part) ? 1 : Entry(car->fire, part) ? 0
																	: -1;
	}

	void SetOnBoost(UInt32 vehicle, const char* part, int boost)
	{
		Car* car = boost >= 0 ? Own(vehicle) : Find(vehicle);
		if (!car || !part[0] || strchr(part, ',')) return;
		Take(car->boost, part);
		Take(car->fire, part);
		if (boost >= 0) Put(boost ? car->boost : car->fire, part);
		Prune(vehicle);
	}

	const char* Horn(UInt32 vehicle)
	{
		Car* car = Find(vehicle);
		return car && car->horn[0] ? car->horn : nullptr;
	}

	void SetHorn(UInt32 vehicle, const char* voice)
	{
		Car* car = voice ? Own(vehicle) : Find(vehicle);
		if (!car) return;
		strncpy_s(car->horn, voice ? voice : "", _TRUNCATE);
		Prune(vehicle);
	}

	unsigned CopyFitted(UInt32* ids, unsigned capacity)
	{
		unsigned count = 0;
		for (const Car& car : s_cars) {
			if (count == capacity) break;
			if (car.listed && car.parts[0]) ids[count++] = car.vehicle;
		}
		return count;
	}

	void Forget(UInt32 vehicle)
	{
		auto it = Lower(vehicle);
		if (it != s_cars.end() && it->vehicle == vehicle) s_cars.erase(it);
	}

	void BeginLoad()
	{
		if (s_loading) return;
		s_loading = true;
		s_cars.swap(s_beforeLoad);
	}

	void OnPostLoad(bool succeeded)
	{
		if (!s_loading) return;
		if (!succeeded) s_cars.swap(s_beforeLoad);
		s_beforeLoad.clear();
		s_loading = false;
	}

	void Reset()
	{
		s_cars.clear();
	}

	static void WriteText(NVSESerializationInterface* ser, const char* text)
	{
		UInt16 length = (UInt16)strlen(text);
		ser->WriteRecordData(&length, sizeof(length));
		if (length) ser->WriteRecordData(text, length);
	}

	//false once the record has run out or the text would not fit
	static bool ReadText(NVSESerializationInterface* ser, unsigned& left, char* text, unsigned room)
	{
		UInt16 length = 0;
		if (left < sizeof(length)) return false;
		ser->ReadRecordData(&length, sizeof(length));
		left -= sizeof(length);
		if (length >= room || left < length) return false;
		if (length) ser->ReadRecordData(text, length);
		text[length] = '\0';
		left -= length;
		return true;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (s_cars.empty() || !ser->OpenRecord('DRKF', kVersion)) return;
		ser->WriteRecord32((UInt32)s_cars.size());
		for (const Car& car : s_cars) {
			ser->WriteRecord32(car.vehicle);
			ser->WriteRecord8((UInt8)((car.listed ? 1 : 0) | (car.plated ? 2 : 0)));
			WriteText(ser, car.parts);
			WriteText(ser, car.plate);
			WriteText(ser, car.boost);
			WriteText(ser, car.fire);
			WriteText(ser, car.horn);
			ser->WriteRecord8((UInt8)car.purchases.size());
			for (const auto& item : car.purchases) {
				WriteText(ser, item.key);
				ser->WriteRecord32(item.paid);
			}
			ser->WriteRecord32(car.wear.base);
			ser->WriteRecord8((UInt8)car.wear.trophies);
			ser->WriteRecord8(car.wear.blood);
		}
	}

	static bool ReadPurchases(NVSESerializationInterface* ser, unsigned& left, Car& car)
	{
		if (!left) return false;
		unsigned count = ser->ReadRecord8();
		--left;
		if (count > kPurchases) return false;
		for (unsigned i = 0; i < count; ++i) {
			Purchase item;
			if (!ReadText(ser, left, item.key, sizeof(item.key)) || !item.key[0] || strchr(item.key, ',')
				|| (item.key[0] == '@' && !item.key[1]) || Has(car, item.key) || left < sizeof(UInt32)) return false;
			item.paid = ser->ReadRecord32();
			left -= sizeof(UInt32);
			if (item.paid > kMaxPrice) return false;
			car.purchases.push_back(item);
		}
		return true;
	}

	static void KeepLegacyKit(Car& car)
	{
		if (car.horn[0]) {
			Purchase voice{"@"};
			strcat_s(voice.key, sizeof(voice.key), car.horn);
			car.purchases.push_back(voice);
		}
		const char* at = car.parts;
		while (car.listed && *at && car.purchases.size() < kPurchases) {
			size_t length = strcspn(at, ",");
			Purchase item;
			if (length && length < sizeof(item.key) && *at != '@') {
				memcpy(item.key, at, length);
				if (!Has(car, item.key)) car.purchases.push_back(item);
			}
			at += length;
			if (*at) ++at;
		}
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		s_cars.clear();
		if (!version || version > kVersion || length < sizeof(UInt32)) return;
		unsigned count = ser->ReadRecord32(), left = length - sizeof(UInt32);
		for (unsigned i = 0; i < count && i < kCars; ++i) {
			if (left < sizeof(UInt32) + 1) break;
			Car car;
			UInt32 saved = ser->ReadRecord32();
			UInt8 flags = ser->ReadRecord8();
			left -= sizeof(UInt32) + 1;
			if (!ReadText(ser, left, car.parts, sizeof(car.parts)) || !ReadText(ser, left, car.plate, sizeof(car.plate))
				|| !ReadText(ser, left, car.boost, sizeof(car.boost)) || !ReadText(ser, left, car.fire, sizeof(car.fire))
				|| (version >= 2 && !ReadText(ser, left, car.horn, sizeof(car.horn))))
				break;
			car.listed = (flags & 1) != 0;
			car.plated = (flags & 2) != 0;
			if (version < 3) KeepLegacyKit(car);
			else if (!ReadPurchases(ser, left, car)) break;
			if (version >= 4) {
				constexpr unsigned kWearBytes = sizeof(UInt32) + 2;
				if (left < kWearBytes) break;
				left -= kWearBytes;
				UInt32 base = ser->ReadRecord32(), resolved = 0;
				UInt8 trophies = ser->ReadRecord8(), blood = ser->ReadRecord8();
				constexpr UInt8 kEnds = HungParts::kFront | HungParts::kRear | HungParts::kSide | HungParts::kGrind;
				if (base && trophies <= HungParts::kTrophies && !(blood & ~kEnds)
					&& ser->ResolveRefID(base, &resolved) && resolved)
					car.wear = {resolved, trophies, blood};
			}
			if (!ser->ResolveRefID(saved, &car.vehicle) || !car.vehicle) continue;
			if (UInt32 migrated = OneBody::MigratedHullFor(car.vehicle)) car.vehicle = migrated;
			auto it = Lower(car.vehicle);
			if (it == s_cars.end() || it->vehicle != car.vehicle) s_cars.insert(it, car);
		}
		Log("kit fits: %u cars read from the save", (unsigned)s_cars.size());
	}
}
