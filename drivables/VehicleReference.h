#pragma once

#include "SceneApi.h"
#include "SpawnRetirement.h"

namespace Drivables {
	//a created id may already refer to another object after an engine callback
	class VehicleReference {
		UInt32 world = SpawnedActorWorld();
		UInt32 base;
		uintptr_t address;

	public:
		const UInt32 id;

		explicit VehicleReference(TESObjectREFR* ref)
			: base(ref && ref->baseForm ? ref->baseForm->refID : 0), address((uintptr_t)ref), id(ref ? ref->refID : 0) {}

		bool CurrentWorld() const { return world == SpawnedActorWorld(); }

		TESObjectREFR* Get() const
		{
			TESForm* form = id && base && CurrentWorld() ? LookupForm(id) : nullptr;
			if (!form || (uintptr_t)form != address || !form->GetIsReference()) return nullptr;
			auto* ref = (TESObjectREFR*)form;
			return !ref->IsDeleted() && ref->baseForm && ref->baseForm->refID == base ? ref : nullptr;
		}
	};
}
