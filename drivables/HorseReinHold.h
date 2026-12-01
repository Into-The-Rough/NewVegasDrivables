#pragma once

class Actor;
class TESObjectREFR;

namespace HorseReinHold {
	//stands each mounted rein's hand end on the rider's fingers, once the rider is placed for the frame
	void Apply(TESObjectREFR* horse, Actor* rider);
}
