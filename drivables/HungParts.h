#pragma once

class NiAVObject;
class TESObjectREFR;

namespace Drivables::HungParts {
	constexpr unsigned kOptions = 24;
	constexpr unsigned kTrophies = 16;

	enum class Fitting : UInt8 {
		Weapon,
		Wheels,
		Spikes,
		Body,
		Glass,
		Windows,
		Plate,
	};

	struct Option {
		char name[24];
		Fitting kind;
		bool fitted;
		//0 guns, 1 flame, 2 cannon, -1 on a part that is no weapon
		SInt8 weapon;
		bool onBoost, defaultBoost;
		//the ends of the car a spiked part gores
		UInt8 ends;
		bool trophies;
	};

	//every part made for the car's body and whether the car wears it, 0 for a car with no kit. reads memory only
	unsigned Options(UInt32 vehicle, Option* options, unsigned room);
	void Registration(UInt32 id, char* text, UInt32 size);
	UInt32 CatalogueRevision();
	void PrepareOptions(UInt32 vehicle);
	const char* ConfigPath();
	void Select(UInt32 vehicle, Option* options, unsigned count, const char* part, bool fitted);
	bool CanFit(UInt32 vehicle, const Option* options, unsigned count);
	void Refit(UInt32 vehicle);
	void RefreshFilms(TESObjectREFR* vehicle, UInt8 state);
	void Preview(NiAVObject* model, UInt32 vehicle, const char* worn = "", const char* registration = "");
	void Update(float dt, bool gameplay);
	//a fitted gun part owns the ride's fire control
	bool Armed(UInt32 vehicle);
	//the weapon toggle in a gunned car: a pad's first press brings the car's weapons to its triggers, the next hands on.
	//returns the press left for the rider's own weapon
	bool Toggle(UInt32 vehicle, bool pressed);
	//the player holds the aim control in a gunned car, its guns follow the view
	bool FreeLook(UInt32 vehicle);
	enum End : UInt8 {
		kFront = 1,
		kRear = 2,
		kSide = 4,
		kGrind = 8,
	};
	enum Does : UInt8 {
		kFiresGuns = 1,
		kFiresFlames = 2,
		kFiresCannon = 4,
		kFiresOnBoost = 8,
		kGores = 16,
		kSlices = 32,
	};
	//what the car's fitted parts do, for the cards that teach them
	unsigned Wears(UInt32 vehicle);
	//the car wears spikes on the end it is travelling toward
	bool Spiked(UInt32 vehicle, bool forward);
	//the car pushes a grinder ahead of it
	bool Grinds(UInt32 vehicle, bool forward);
	//the car's next empty trophy place is filled
	void Trophy(UInt32 vehicle);
	//the spike parts on these ends of the car show their blood from here on
	void Bloody(UInt32 vehicle, UInt8 ends);
	void Reload();
	void Reset();
}
