#pragma once

class Actor;
class TESObjectREFR;

namespace HorseReinHold {
	//stands each mounted rein's hand end on the rider's fingers, once the rider is placed for the frame
	void Apply(TESObjectREFR* horse, Actor* rider, unsigned sideMask = 3, float dt = -1.0f, float sag = 0);
	void Clear(unsigned horseID);
}
