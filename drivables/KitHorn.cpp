#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "KitHorn.h"
#include "KitFits.h"
#include "Config.h"
#include "VehicleProfiles.h"
#include "SceneApi.h"
#include "audio/CueApi.h"
#include "audio/LoopApi.h"
#include "Log.h"
#include <cstring>

namespace Drivables::KitHorn {
#define HORN_FOLDER "Data\\Sound\\fx\\drivables\\"

	static const struct Voice {
		const char* key;
		const char* label;
		const char* blast;
		const char* loop;
	} kVoices[] = {
		{"ahooga", "AHOOGA KLAXON", HORN_FOLDER "horn_ahooga\\horn.wav", nullptr},
		{"airhorns", "AIR HORNS", HORN_FOLDER "horn_airhorns\\horn.wav", HORN_FOLDER "horn_airhorns\\horn_loop.wav"},
		{"cucaracha", "LA CUCARACHA", HORN_FOLDER "horn_cucaracha\\horn.wav", nullptr},
		{"clown", "CLOWN HONK", HORN_FOLDER "horn_clown\\horn.wav", nullptr},
		{"sick", "SICK HORN", HORN_FOLDER "horn_sick\\horn.wav", nullptr},
		{"whistle", "STEAM WHISTLE", HORN_FOLDER "horn_whistle\\horn.wav", HORN_FOLDER "horn_whistle\\horn_loop.wav"},
		{"bell", "BICYCLE BELL", HORN_FOLDER "bicycle\\bell.wav", nullptr},
		{"rustycar", "OLD CAR", HORN_FOLDER "rustycar\\horn.wav", HORN_FOLDER "rustycar\\horn_loop.wav"},
		{"corvega", "CORVEGA", HORN_FOLDER "corvega\\horn.wav", HORN_FOLDER "corvega\\horn_loop.wav"},
		{"highwayman", "HIGHWAYMAN", HORN_FOLDER "highwayman\\horn.wav", HORN_FOLDER "highwayman\\horn_loop.wav"},
		{"hotrod", "HOT ROD", HORN_FOLDER "hotrod\\horn.wav", HORN_FOLDER "hotrod\\horn_loop.wav"},
		{"buggy", "BUGGY", HORN_FOLDER "buggy\\horn.wav", HORN_FOLDER "buggy\\horn_loop.wav"},
		{"buggy736", "TYPE 736", HORN_FOLDER "buggy736\\horn.wav", HORN_FOLDER "buggy736\\horn_loop.wav"},
		{"truck", "TRUCK", HORN_FOLDER "truck\\horn.wav", HORN_FOLDER "truck\\horn_loop.wav"},
		{"hummer", "HUMMER", HORN_FOLDER "hummer\\horn.wav", HORN_FOLDER "hummer\\horn_loop.wav"},
		{"loader", "LOADER", HORN_FOLDER "bucket_loader\\horn.wav", HORN_FOLDER "bucket_loader\\horn_loop.wav"},
		{"cleaner", "STREET CLEANER", HORN_FOLDER "street_cleaner\\horn.wav", HORN_FOLDER "street_cleaner\\horn_loop.wav"},
		{"golfcart", "GOLF CART", HORN_FOLDER "golfcart\\horn.wav", HORN_FOLDER "golfcart\\horn_loop.wav"},
		{"motorcycle", "MOTORCYCLE", HORN_FOLDER "motorcycle\\horn.wav", HORN_FOLDER "motorcycle\\horn_loop.wav"},
		{"scrambler", "SCRAMBLER", HORN_FOLDER "scrambler\\horn.wav", HORN_FOLDER "scrambler\\horn_loop.wav"},
		{"shuriken", "SHURIKEN", HORN_FOLDER "shuriken\\horn.wav", HORN_FOLDER "shuriken\\horn_loop.wav"},
		{"hovercraft", "HOVERCRAFT", HORN_FOLDER "hovercraft\\horn.wav", HORN_FOLDER "hovercraft\\horn_loop.wav"},
	};

#undef HORN_FOLDER

	static int Fitted(UInt32 vehicle)
	{
		const char* key = KitFits::Horn(vehicle);
		for (int i = 0; key && i < (int)_countof(kVoices); ++i)
			if (!strcmp(kVoices[i].key, key)) return i;
		return -1;
	}

	bool Offered(TESObjectREFR* vehicle)
	{
		const Config* config = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		return config && !config->siren && !config->repulsor && !SoundDisabled(config->sndHorn);
	}

	unsigned Voices() { return _countof(kVoices) + 1; }

	const char* Name(unsigned slot)
	{
		return slot && slot <= _countof(kVoices) ? kVoices[slot - 1].label : "STANDARD";
	}

	unsigned Slot(UInt32 vehicle) { return Fitted(vehicle) + 1; }

	const char* Key(unsigned slot)
	{
		return slot && slot <= _countof(kVoices) ? kVoices[slot - 1].key : nullptr;
	}

	void Preview(UInt32 vehicle, unsigned slot)
	{
		TESForm* form = LookupForm(vehicle);
		const Config* config = form && form->GetIsReference() ? ProfileForVehicle((TESObjectREFR*)form) : nullptr;
		const char* path = Key(slot) ? kVoices[slot - 1].blast : config ? config->sndHorn
																		: "";
		if (!SoundDisabled(path)) PlayVehicleSound(path);
	}

	const char* Blast(UInt32 vehicle, const char* own)
	{
		int voice = Fitted(vehicle);
		return voice < 0 ? own : kVoices[voice].blast;
	}

	const char* Loop(UInt32 vehicle, const char* own)
	{
		int voice = Fitted(vehicle);
		return voice < 0 ? own : kVoices[voice].loop;
	}
}
