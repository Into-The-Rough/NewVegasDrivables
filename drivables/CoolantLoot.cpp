#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "CoolantLoot.h"
#include "Config.h"
#include "Log.h"
#include "SceneApi.h"

namespace Drivables::CoolantLoot
{
	//vanilla toolbox, factory, military and fire house clutter lists
	constexpr UInt32 kCoolantLists[] = {
		0x00031DAF, 0x0016BAEC, 0x0016BAED, 0x0016BAEE,
		0x0008426D, 0x0008427C, 0x0016BB29, 0x0016BB2E};
	constexpr UInt32 kJerrycanLists[] = {
		0x00031DAF, 0x0016BAEC, 0x0016BAED, 0x0016BAEE, 0x000389AA,
		0x0008426D, 0x0008427E, 0x0008427C, 0x0008427D, 0x000E766A,
		0x0016BB29, 0x0016BB2E};
	constexpr UInt32 kGameHeapSingleton = 0x11F6238;
	static bool s_injected;
	static TESGlobal* s_coolantChance;
	static TESGlobal* s_jerrycanChance;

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
		if (!data || !extra) return;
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
		if (!node) return;
		node->data = head->data;
		node->next = head->next;
		head->data = data;
		head->next = node;
	}

	template<unsigned N>
	static TESGlobal* InjectPool(const char* lootEdid, const char* chanceEdid, const UInt32 (&lists)[N])
	{
		TESForm* loot = Base(lootEdid);
		TESForm* chance = Base(chanceEdid);
		if (!loot || loot->typeID != kFormType_TESLevItem || !chance || chance->typeID != kFormType_TESGlobal) return nullptr;
		for (UInt32 id : lists) {
			TESForm* form = LookupForm(id);
			if (!form || form->typeID != kFormType_TESLevItem) continue;
			TESLeveledList& list = ((TESLevItem*)form)->list;
			if (!Contains(list, loot)) AddEntry(list, loot);
		}
		return (TESGlobal*)chance;
	}

	static void Inject()
	{
		if (s_injected) return;
		s_injected = true;
		s_coolantChance = InjectPool("DrvCoolantLoot", "DrvCoolantLootChance", kCoolantLists);
		s_jerrycanChance = InjectPool("DrvJerrycanLoot", "DrvJerrycanLootChance", kJerrycanLists);
		if (!s_coolantChance || !s_jerrycanChance)
			Log("clutter loot: missing ESM LVLI/GLOB forms (coolant=%d jerrycan=%d)", s_coolantChance != nullptr, s_jerrycanChance != nullptr);
	}

	static void SyncChance(TESGlobal* global, bool enabled, float pct)
	{
		if (!global) return;
		float chance = enabled ? pct : 0.0f;
		if (chance < 0) chance = 0;
		else if (chance > 100) chance = 100;
		float none = 100.0f - chance;
		if (global->data != none) global->data = none;
	}

	void Init(const Config& config)
	{
		Update(config);
	}

	void Update(const Config& config)
	{
		if (!s_injected) Inject();
		SyncChance(s_coolantChance, config.coolantLoot, config.coolantLootChance);
		SyncChance(s_jerrycanChance, config.jerrycanLoot, config.jerrycanLootChance);
	}
}
