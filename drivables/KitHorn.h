#pragma once

//the horn the player has fitted to one car, any of the fleet's voices
namespace Drivables::KitHorn {
	//false for a car with no horn or a siren on the horn control
	bool Offered(TESObjectREFR* vehicle);
	//every horn a car can be given, slot 0 is the car's own
	unsigned Voices();
	const char* Name(unsigned slot);
	unsigned Slot(UInt32 vehicle);
	const char* Key(unsigned slot);
	void Preview(UInt32 vehicle, unsigned slot);
	const char* Blast(UInt32 vehicle, const char* own);
	//null for a voice that only sounds once
	const char* Loop(UInt32 vehicle, const char* own);
}
