#pragma once

#include "nvse/GameObjects.h"

namespace Drivables::NativeOwnership
{
	constexpr UInt32 kChangedOwnership = 0x40;
	inline bool IsPersonal(TESForm* owner, Actor* actor)
	{
		return owner && actor && (owner == actor || owner == actor->baseForm);
	}

	inline void Set(TESObjectREFR* ref, TESForm* owner)
	{
		if (!ref) return;
		//the headers expose the owner predicates but no ownership-extra setter
		ThisCall<void>(0x419700, &ref->extraDataList, owner);
		ref->MarkAsModified(kChangedOwnership);
	}

	inline void ReportTheft(Actor* thief, TESObjectREFR* target, TESForm* owner, int value)
	{
		//native stealalarm's null-item branch takes the value in its fifth argument
		ThisCall<void>(0x8BFA40, thief, target, nullptr, 0, value, owner);
	}

	//the owning actor the steal alarm reports to: the owner itself, or a loaded actor of the owner's base
	inline Actor* OwningActor(TESForm* owner)
	{
		if (!owner) return nullptr;
		if (owner->IsActor()) return (Actor*)owner;
		if (owner->typeID != kFormType_TESNPC) return nullptr;
		return ThisCall<Actor*>(0x970A20, (void*)0x11E0E80, owner, 1);
	}

	//the steal alarm only warns the first time in a day, a witnessed theft of a mount is the fight it
	//starts on the second, the same virtual with the same arguments
	inline void StartCombatWith(Actor* actor, Actor* target)
	{
		using StartCombat = void(__thiscall*)(Actor*, Actor*, void*, bool, bool, bool, int, bool, void*);
		(*(StartCombat**)actor)[0x424 / 4](actor, target, nullptr, true, false, false, 0, true, nullptr);
	}

	inline bool OwnerFightsTheft(Actor* thief, TESForm* owner)
	{
		Actor* actor = OwningActor(owner);
		if (!actor || actor == thief || actor->GetDead() || !actor->parentCell) return false;
		using IgnoreCrime = bool(__thiscall*)(Actor*);
		if ((*(IgnoreCrime**)actor)[0x320 / 4](actor)) return false;
		bool seen = false;
		if (ThisCall<int>(0x8A0D10, actor, false, thief, &seen, false, false, false, nullptr) <= 0) return false;
		StartCombatWith(actor, thief);
		return true;
	}
}
