#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "RiderPackageRefs.h"

namespace Drivables::RiderPackageRefs
{
	constexpr UInt8 kTargetType_LinkedReference = 3;

	static TESObjectREFR* AsRef(TESForm* form)
	{
		return form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form) : nullptr;
	}

	TESObjectREFR* Linked(TESObjectREFR* ref)
	{
		//native linked-ref getter: thiscall, no stack args, nullable ref return
		return ref ? ThisCall<TESObjectREFR*>(0x569B80, ref) : nullptr;
	}

	TESObjectREFR* Location(TESPackage* package, Actor* actor)
	{
		if (!package || !package->location) return nullptr;
		const TESPackage::LocationData* location = package->location;
		if (location->locationType == TESPackage::LocationData::kPackLocation_LinkedReference)
			return Linked(actor);
		if (location->locationType == TESPackage::LocationData::kPackLocation_NearReference)
			return AsRef(location->object.form);
		return nullptr;
	}

	TESObjectREFR* Target(TESPackage* package, Actor* actor)
	{
		//the full process resolver also searches and changes package state
		if (!package || !package->target) return nullptr;
		const TESPackage::TargetData* target = package->target;
		if (target->targetType == kTargetType_LinkedReference)
			return Linked(actor);
		if (target->targetType == TESPackage::kTargetType_Refr)
			return AsRef(target->target.form);
		return nullptr;
	}
}
