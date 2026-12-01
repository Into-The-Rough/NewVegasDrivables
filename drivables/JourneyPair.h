#pragma once
#include "JourneyLedger.h"

class TESObjectREFR;
class Actor;
struct NiVector3;

namespace Drivables::JourneyPair
{
	struct Identity { unsigned id = 0, base = 0, world = 0; TESObjectREFR* pointer = nullptr; };
	Identity Capture(unsigned id, unsigned base);
	//a levelled rider's base is rebuilt under a new id on every load, a saved rider is known by its reference
	Identity Rider(unsigned id);
	TESObjectREFR* Resolve(const Identity& identity);
	//the ride at its place on the road, its rider at the spot beside it
	bool Create(JourneyLedger::Entry& entry, unsigned anchor, const NiVector3& at, const NiVector3& beside);
	bool Move(const Identity& ref, unsigned anchor, const NiVector3& at);
}
