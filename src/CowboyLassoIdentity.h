#pragma once

namespace Drivables::CaptiveIdentity {
	inline bool Created(UInt32 id) { return (id >> 24) == 0xFF; }

	inline UInt32 Base(Actor* actor)
	{
		if (!actor || !actor->baseForm) return 0;
		UInt32 id = actor->baseForm->refID;
		if (!Created(id)) return id;
		//the generated actor base changes on load, the template survives
		auto* level = static_cast<ExtraLeveledCreature*>(actor->extraDataList.GetByType(kXData_ExtraLeveledCreature));
		if (!level) return 0;
		if (level->baseForm && !Created(level->baseForm->refID)) return level->baseForm->refID;
		return level->actorBase && !Created(level->actorBase->refID) ? level->actorBase->refID : 0;
	}

	inline bool Matches(Actor* actor, UInt32 expected)
	{
		if (!actor || !actor->baseForm) return false;
		if (!expected) return !Created(actor->refID);
		return !Created(expected) && Base(actor) == expected;
	}

	inline bool ResolveReference(NVSESerializationInterface* ser, UInt32 saved, UInt32& id)
	{
		return saved && ser->ResolveRefID(saved, &id) && id && Created(saved) == Created(id);
	}

	inline bool Resolve(NVSESerializationInterface* ser, UInt32 saved, UInt32 savedBase, UInt32& id, UInt32& base)
	{
		base = 0;
		if (!ResolveReference(ser, saved, id)) return false;
		if (savedBase && !Created(savedBase))
			return ser->ResolveRefID(savedBase, &base) && base && !Created(base);
		return !Created(id);
	}
}
