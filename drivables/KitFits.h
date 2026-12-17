#pragma once

struct NVSESerializationInterface;

//what the player has made of one car's kit, kept with the save
namespace Drivables::KitFits {
	constexpr unsigned kCars = 512;
	constexpr unsigned kListChars = 512;
	constexpr unsigned kPlateChars = 12;
	constexpr unsigned kHornChars = 23;

	struct Wear {
		UInt32 base = 0;
		unsigned trophies = 0;
		UInt8 blood = 0;
	};

	Wear Condition(UInt32 vehicle, UInt32 base);
	void SetCondition(UInt32 vehicle, Wear wear);

	struct Purchase {
		char key[kHornChars + 2] = "";
		UInt32 paid = 0;
	};
	constexpr unsigned kMaxPrice = 200000;
	bool Owned(UInt32 vehicle, const char* key);
	bool Room(UInt32 vehicle, unsigned count);
	bool Record(UInt32 vehicle, const Purchase* items, unsigned count);
	UInt32 Salvage(UInt32 vehicle);

	//the parts the car wears, null on a standard car
	const char* Parts(UInt32 vehicle);
	float DamageScale(UInt32 vehicle);
	void SetParts(UInt32 vehicle, const char* list);
	//the car's own registration, null while it reads its kind's
	const char* Plate(UInt32 vehicle);
	void SetPlate(UInt32 vehicle, const char* text);
	//1 with the weapon part on the boost control, 0 on the fire control, -1 while it keeps its kind's
	int OnBoost(UInt32 vehicle, const char* part);
	void SetOnBoost(UInt32 vehicle, const char* part, int boost);
	//the horn voice fitted to the car, null while it keeps its own
	const char* Horn(UInt32 vehicle);
	void SetHorn(UInt32 vehicle, const char* voice);
	unsigned CopyFitted(UInt32* ids, unsigned capacity);
	void Forget(UInt32 vehicle);
	void BeginLoad();
	void OnPostLoad(bool succeeded);
	void Reset();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
}
