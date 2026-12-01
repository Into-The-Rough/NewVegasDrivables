#pragma once
#include <algorithm>

static unsigned cellLocks = 0;

struct ScriptReferences {
	std::vector<TESObjectREFR*> entries;

	template<class Matcher> UInt32 CountIf(Matcher match) const
	{
		assert(cellLocks);
		return static_cast<UInt32>(std::count(entries.begin(), entries.end(), match));
	}
};

struct TESObjectCELL {
	struct RenderData { ScriptReferences scriptedNonActors; };

	UInt32 refID = 0;
	RenderData* renderData = nullptr;
	unsigned locks = 0, removals = 0;
	bool refuseRemoval = false;

	void RefLockEnter()
	{
		assert(!locks);
		++locks;
		++cellLocks;
	}

	void RefLockLeave()
	{
		assert(locks == 1);
		--locks;
		--cellLocks;
	}
};

template<class R> R ThisCall(UInt32 address, TESObjectCELL* cell, Actor* actor)
{
	assert(address == 0x545590 && cell->locks == 1);
	++cell->removals;
	auto& refs = cell->renderData->scriptedNonActors.entries;
	if (cell->refuseRemoval || refs.empty()) return;
	auto found = std::find(refs.begin(), refs.end(), actor);
	if (found != refs.end()) refs.erase(found);
}
