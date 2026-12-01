#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "CoolantLoot.h"
#include "Config.h"
#include "SceneApi.h"

namespace Drivables::CoolantLoot
{
	//vanilla toolbox, factory, military and fire house clutter lists
	constexpr UInt32 kLists[] = { 0x00031DAF, 0x0016BAEC, 0x0016BAED, 0x0016BAEE, 0x0008426D, 0x0008427C, 0x0016BB29, 0x0016BB2E };
	constexpr UInt32 kGameHeapSingleton = 0x11F6238;
	static bool s_injected;
	static TESGlobal* s_chance;

	static TESForm* Base(const char* editorID)
	{
		return ((TESForm*(__cdecl*)(const char*))0x483A00)(editorID);
	}

	static void* GameAlloc(UInt32 size)
	{
		return ThisCall<void*>(0xAA3E40, (void*)kGameHeapSingleton, size);
	}

	static bool Contains(TESLeveledList& list, TESForm* form)
	{
		for (auto* node = list.list.Head(); node; node = node->next)
			if (node->data && node->data->form == form) return true;
		return false;
	}

	static void AddEntry(TESLeveledList& list, TESForm* form)
	{
		//level 1 sorts ahead of every vanilla entry, extra matches what the record loader allocates
		auto* data = (TESLeveledList::ListData*)GameAlloc(sizeof(TESLeveledList::ListData));
		auto* extra = (ContainerExtra*)GameAlloc(sizeof(ContainerExtra));
		extra->ownerFaction = nullptr;
		extra->globalVar = nullptr;
		extra->health = 1.0f;
		data->form = form;
		data->level = 1;
		data->count = 1;
		data->extra = extra;
		auto* head = list.list.Head();
		if (!head->data) { head->data = data; return; }
		using Node = tList<TESLeveledList::ListData>::Node;
		auto* node = (Node*)GameAlloc(sizeof(Node));
		node->data = head->data;
		node->next = head->next;
		head->data = data;
		head->next = node;
	}

	static void Inject()
	{
		TESForm* loot = Base("DrvCoolantLoot");
		TESForm* chance = Base("DrvCoolantLootChance");
		if (!loot || loot->typeID != kFormType_TESLevItem || !chance || chance->typeID != kFormType_TESGlobal) return;
		s_chance = (TESGlobal*)chance;
		for (UInt32 id : kLists) {
			TESForm* form = LookupForm(id);
			if (!form || form->typeID != kFormType_TESLevItem) continue;
			TESLeveledList& list = ((TESLevItem*)form)->list;
			if (!Contains(list, loot)) AddEntry(list, loot);
		}
		s_injected = true;
	}

	void Update(const Config& config)
	{
		if (!s_injected) Inject();
		if (!s_chance) return;
		float chance = config.coolantLoot ? config.coolantLootChance : 0.0f;
		if (chance < 0) chance = 0;
		else if (chance > 100) chance = 100;
		float none = 100.0f - chance;
		if (s_chance->data != none) s_chance->data = none;
	}
}
