#pragma once

class TESObjectREFR;

//the car press on Gibson's driveway: a vehicle is parked on the bed, the controls quote its
//scrap value and the head comes down on it, leaving a crushed car on the bed until the player looks away
namespace Drivables::ScrapyardCrusher {
	bool Activate(TESObjectREFR* target, TESObjectREFR* activator);
	UInt32 VehicleOnBed();
	bool Pressing(TESObjectREFR* vehicle);
	void Update(float dt);
	void Reset();
}
