#pragma once

class Actor;
class TESObjectREFR;

//a spawned rider wears what its records give it
namespace Drivables::RiderOutfit {
	//straight after placeatme: an npc whose leveled inventory came up without armour rolls it again
	void Dress(TESObjectREFR* spawned);
	//one line per ride start: what an ai rider wears on its upper body and how much armour it carries
	void Report(Actor* rider);
}
