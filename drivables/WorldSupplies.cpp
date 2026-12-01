#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameSettings.h"
#include "nvse/PluginAPI.h"
#include "WorldSupplies.h"
#include "Config.h"
#include "ReferenceMoveApi.h"
#include "SceneApi.h"
#include "VehicleServiceTransactions.h"
#include <cmath>
#include <cstdlib>
#include <vector>

namespace Drivables::WorldSupplies
{
	constexpr UInt32 kRecordType = 'DWSP';
	constexpr UInt32 kRecordVersion = 2;
	constexpr UInt32 kSetRefPersists = 0x565480;
	constexpr unsigned kFeedMax = 3;
	constexpr float kPollSeconds = 2.0f;
	constexpr float kFeedRadius = 70.0f;
	constexpr double kDefaultRespawnHours = 72.0;
	//merchant chests: old lady gibson, quartermaster mayes, dale barton, boomer munitions manager, knight torres
	struct VendorStock { UInt32 chest; const char* item; bool Config::*enabled; };
	constexpr VendorStock kVendors[] = {
		{ 0x0008EE77, "DrvJerrycan", &Config::vendorJerryCans }, { 0x00128FF4, "DrvJerrycan", &Config::vendorJerryCans },
		{ 0x0011FC4C, "DrvJerrycan", &Config::vendorJerryCans }, { 0x001731AF, "DrvJerrycan", &Config::vendorJerryCans },
		{ 0x001731AF, "DrvReactorCoolant", &Config::vendorCoolant }, { 0x000E3415, "DrvReactorCoolant", &Config::vendorCoolant } };
	constexpr unsigned kVendorCount = sizeof kVendors / sizeof *kVendors;

	struct Post { UInt32 refID = 0; double dropped = 0; UInt32 feed[kFeedMax] = {}; };
	struct Vendor { double stocked = 0; };
	static std::vector<Post> s_posts;
	static Vendor s_vendors[kVendorCount];
	static bool s_resolved;
	static float s_poll;

	static double Now()
	{
		GameTimeGlobals* time = GameTimeGlobals::Get();
		if (!time->daysPassed) return 0;
		double days = time->daysPassed->data;
		return std::isfinite(days) ? days : 0;
	}

	static double RespawnDays()
	{
		//GameSettingCollection::GetGameSetting is a map lookup on the collection at +0x10C, not linked here
		Setting* setting = nullptr;
		UInt8* settings = *(UInt8**)0x11C8048;
		char name[] = "iHoursToRespawnCell";
		double hours = settings && ThisCall<bool>(0x853130, settings + 0x10C, name, &setting) && setting && setting->data.i > 0
			? setting->data.i : kDefaultRespawnHours;
		return hours / 24.0;
	}

	static TESObjectREFR* Ref(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		TESObjectREFR* ref = (TESObjectREFR*)form;
		return ref->IsDeleted() ? nullptr : ref;
	}

	static TESForm* Base(const char* editorID)
	{
		return ((TESForm*(__cdecl*)(const char*))0x483A00)(editorID);
	}

	static void Resolve()
	{
		if (s_resolved) return;
		s_resolved = true;
		TESForm* list = Base("DrvHorseHitchingRails");
		if (list && list->typeID == kFormType_BGSListForm)
			for (auto it = ((BGSListForm*)list)->list.Begin(); (bool)it; ++it) {
				TESForm* form = it.Get();
				if (!form || !form->GetIsReference()) continue;
				bool known = false;
				for (const Post& post : s_posts) known |= post.refID == form->refID;
				if (!known) { Post post; post.refID = form->refID; s_posts.push_back(post); }
			}
	}

	static void DropFeed(Post& post, TESObjectREFR* at, TESForm* feed, double now)
	{
		unsigned count = 1 + rand() % kFeedMax;
		float start = (rand() % 360) * 0.0174533f;
		unsigned placed = 0;
		for (unsigned i = 0; i < count; i++) {
			TESObjectREFR* ref = CdeclCall<TESObjectREFR*>(kAddr_PlaceAtMe, at, feed, 1, 0, 0, 0.0f);
			if (!ref) continue;
			float angle = start + i * 2.1f;
			MoveToRef(ref, at, cosf(angle) * kFeedRadius, sinf(angle) * kFeedRadius, 12.0f);
			ThisCall<void>(kSetRefPersists, ref, true);
			post.feed[placed++] = ref->refID;
		}
		for (unsigned i = placed; i < kFeedMax; i++) post.feed[i] = 0;
		post.dropped = now;
	}

	static void UpdatePosts(double now, double respawn)
	{
		TESForm* feed = Base("DrvHorseFeed");
		if (!feed) return;
		for (Post& post : s_posts) {
			TESObjectREFR* at = Ref(post.refID);
			if (!at || !at->parentCell || !at->GetRefNiNode()) continue;
			if (post.dropped > 0 && now - post.dropped < respawn) continue;
			bool remaining = false;
			for (UInt32 refID : post.feed) remaining |= Ref(refID) != nullptr;
			if (remaining) continue;
			DropFeed(post, at, feed, now);
		}
	}

	static void UpdateVendors(const Config& config, double now, double respawn)
	{
		for (unsigned i = 0; i < kVendorCount; i++) {
			const VendorStock& stock = kVendors[i];
			Vendor& vendor = s_vendors[i];
			if (!(config.*stock.enabled)) continue;
			if (vendor.stocked > 0 && now - vendor.stocked < respawn) continue;
			TESForm* item = Base(stock.item);
			TESObjectREFR* chest = Ref(stock.chest);
			if (!item || !chest) continue;
			if (RefItemCount(chest, item) > 0) { vendor.stocked = now; continue; }
			chest->AddItem(item, nullptr, 1);
			vendor.stocked = now;
		}
	}

	void Update(const Config& config, float dt)
	{
		if (!std::isfinite(dt)) return;
		s_poll -= dt;
		if (s_poll > 0) return;
		s_poll = kPollSeconds;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->parentCell) return;
		Resolve();
		double now = Now();
		if (now <= 0) return;
		double respawn = RespawnDays();
		if (config.horseFeedDrops) UpdatePosts(now, respawn);
		UpdateVendors(config, now, respawn);
	}

	void Reset()
	{
		s_posts.clear();
		for (Vendor& vendor : s_vendors) vendor = Vendor();
		s_resolved = false;
		s_poll = 0;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (s_posts.empty() || !ser->OpenRecord(kRecordType, kRecordVersion)) return;
		ser->WriteRecord32((UInt32)s_posts.size());
		for (const Post& post : s_posts) {
			ser->WriteRecord32(post.refID);
			ser->WriteRecordData(&post.dropped, sizeof post.dropped);
			for (UInt32 refID : post.feed) ser->WriteRecord32(refID);
		}
		ser->WriteRecord32(kVendorCount);
		for (unsigned i = 0; i < kVendorCount; i++) {
			TESForm* item = Base(kVendors[i].item);
			ser->WriteRecord32(kVendors[i].chest);
			ser->WriteRecord32(item ? item->refID : 0);
			ser->WriteRecordData(&s_vendors[i].stocked, sizeof s_vendors[i].stocked);
		}
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		Reset();
		if ((version != 1 && version != kRecordVersion) || length < sizeof(UInt32)) return;
		UInt32 count = ser->ReadRecord32();
		if (count > 64) return;
		for (UInt32 i = 0; i < count; i++) {
			Post post;
			UInt32 saved = ser->ReadRecord32();
			ser->ReadRecordData(&post.dropped, sizeof post.dropped);
			for (UInt32& refID : post.feed) {
				UInt32 old = ser->ReadRecord32(), resolved = 0;
				refID = old && ser->ResolveRefID(old, &resolved) ? resolved : 0;
			}
			if (saved && ser->ResolveRefID(saved, &post.refID) && std::isfinite(post.dropped)) s_posts.push_back(post);
		}
		//version 1 rows carry no item and were all jerry cans
		TESForm* jerry = Base("DrvJerrycan");
		UInt32 vendors = ser->ReadRecord32();
		if (vendors > 16) return;
		for (UInt32 i = 0; i < vendors; i++) {
			UInt32 chest = ser->ReadRecord32();
			UInt32 item = jerry ? jerry->refID : 0;
			if (version >= 2) {
				UInt32 saved = ser->ReadRecord32();
				item = 0;
				if (saved) ser->ResolveRefID(saved, &item);
			}
			double stocked = 0;
			ser->ReadRecordData(&stocked, sizeof stocked);
			if (!item || !std::isfinite(stocked)) continue;
			for (unsigned j = 0; j < kVendorCount; j++) {
				TESForm* base = kVendors[j].chest == chest ? Base(kVendors[j].item) : nullptr;
				if (base && base->refID == item) s_vendors[j].stocked = stocked;
			}
		}
		s_resolved = true;
	}
}
