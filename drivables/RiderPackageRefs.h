#pragma once

class Actor;
class TESObjectREFR;
class TESPackage;

namespace Drivables::RiderPackageRefs
{
	TESObjectREFR* Linked(TESObjectREFR* ref);
	TESObjectREFR* Location(TESPackage* package, Actor* actor);
	TESObjectREFR* Target(TESPackage* package, Actor* actor);
}
