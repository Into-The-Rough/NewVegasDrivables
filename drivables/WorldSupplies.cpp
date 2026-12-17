#include "nvse/GameAPI.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameSettings.h"
#include "nvse/PluginAPI.h"
#include "nvse/GameUI.h"
#include "WorldSupplies.h"
#include "Config.h"
#include "ReferenceMoveApi.h"
#include "SceneApi.h"
#include "VehicleServiceTransactions.h"
#include "Log.h"
#include <cmath>
#include <cstdlib>
#include <vector>

namespace Drivables::WorldSupplies
{
	constexpr UInt32 kRecordType = 'DWSP';
	constexpr UInt32 kRecordVersion = 5;
	constexpr UInt32 kSetRefPersists = 0x565480;
	constexpr UInt32 kGameHeapSingleton = 0x11F6238;
	constexpr UInt32 kTorresNpc = 0x000E27E5;
	constexpr UInt32 kServiceMisc = 0x00000400;
	constexpr UInt8 kContainerRespawns = 0x02;
	constexpr UInt8 kKindJerry = 0x01;
	constexpr UInt8 kKindCoolant = 0x02;
	constexpr UInt8 kKindAll = kKindJerry | kKindCoolant;
	constexpr UInt32 kSavedRowsMax = 64;
	constexpr UInt32 kWingsuit = 2, kGlider = 3;
	constexpr unsigned kFeedMax = 3;
	constexpr float kPollSeconds = 2.0f;
	constexpr float kFeedRadius = 70.0f;
	constexpr double kDefaultRespawnHours = 72.0;

	struct VendorStock {
		UInt32 chestRef;
		UInt32 containerBase;
		SInt32 count;
		bool coolant;
	};
	//early, mid and faction merchants (all verified kService_Misc except HVTorres, synced from bVendorCoolant)
	constexpr VendorStock kVendors[] = {
		{0x00104C7A, 0x00104C7B, 2, false}, //chet
		{0x000A23D6, 0x000A23D7, 2, false}, //johnson nash
		{0x00146CBD, 0x00146CBE, 2, false}, //lacey
		{0x00172678, 0x0008D21E, 2, false}, //cliff briscoe
		{0x0008EE77, 0x000842D5, 3, false}, //old lady gibson
		{0x000E605F, 0x000E605E, 2, false}, //alexander
		{0x000FD56D, 0x000FD56C, 3, false}, //blake
		{0x00113215, 0x00113212, 2, false}, //ralph
		{0x0017B7E8, 0x00167C59, 2, false}, //miguel
		{0x00128FF4, 0x00128FF3, 2, false}, //quartermaster mayes
		{0x0011FC4C, 0x0011FC4B, 2, false}, //dale barton
		{0x001731AF, 0x001731B8, 3, false}, //boomer munitions manager
		{0x0015C54C, 0x0015C54B, 3, false}, //quartermaster bardon
		{0x00158A1D, 0x00158A1C, 2, false}, //great khan armorer
		{0x001731AF, 0x001731B8, 2, true}, //boomer munitions manager
		{0x0011A2A1, 0x0011A29F, 2, true}, //gloria van graff
		{0x000ED4CF, 0x000ED4D0, 2, true}, //vendortron
		{0x0015C54C, 0x0015C54B, 1, true}, //quartermaster bardon
		{0x000E3415, 0x000E3412, 2, true} //knight torres
	};
	constexpr unsigned kVendorCount = sizeof kVendors / sizeof *kVendors;

	struct AerialVendorStock {
		UInt32 chestRef;
		UInt32 containerBase;
		bool wingsuit;
	};

	//verified kService_Apparel + kService_Misc respawning chests
	constexpr AerialVendorStock kAerialVendors[] = {
		{0x001731AF, 0x001731B8, true}, //boomer munitions manager
		{0x0015C54C, 0x0015C54B, true}, //quartermaster bardon
		{0x000FD56D, 0x000FD56C, true}, //blake
		{0x001731AF, 0x001731B8, false} //boomer munitions manager
	};
	constexpr unsigned kAerialVendorCount = sizeof kAerialVendors / sizeof *kAerialVendors;

	struct Post { UInt32 refID = 0; double dropped = 0; UInt32 feed[kFeedMax] = {}; };
	static std::vector<Post> s_posts;
	static double s_toppedUp[kVendorCount];
	static bool s_aerialSeeded[kAerialVendorCount];
	static bool s_injected;
	static bool s_resolved;
	static UInt8 s_vendorMigrated;
	static float s_poll;
	static TESGlobal* s_jerryChance;
	static TESGlobal* s_coolantChance;
	static TESObjectMISC* s_jerrycan;
	static TESNPC* s_torres;
	static UInt32 s_torresServices;

	static void* GameAlloc(UInt32 size)
	{
		return ThisCall<void*>(0xAA3E40, (void*)kGameHeapSingleton, size);
	}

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

	static void AppendContainerEntry(TESContainer& container, TESForm* item, SInt32 count)
	{
		//tail-append preserves existing LVLI indices tracked by InventoryChanges::4D1440
		using Node = tList<TESContainer::FormCount>::Node;
		Node* head = container.formCountList.Head();
		Node* tail = head;
		for (Node* node = head; node; node = node->next) {
			if (node->data && node->data->form == item) return;
			tail = node;
		}
		auto* entry = (TESContainer::FormCount*)GameAlloc(sizeof(TESContainer::FormCount));
		if (!entry) return;
		entry->count = count;
		entry->form = item;
		entry->contExtraData = nullptr;
		if (!head->data) {
			head->data = entry;
			return;
		}
		auto* node = (Node*)GameAlloc(sizeof(Node));
		if (!node) return;
		node->data = entry;
		node->next = nullptr;
		tail->next = node;
	}

	static void SyncVendorGlobals(const Config& config)
	{
		if (s_jerryChance) {
			float none = config.vendorJerryCans ? 0.0f : 100.0f;
			if (s_jerryChance->data != none) s_jerryChance->data = none;
		}
		if (s_coolantChance) {
			float none = config.vendorCoolant ? 0.0f : 100.0f;
			if (s_coolantChance->data != none) s_coolantChance->data = none;
		}
		if (s_jerrycan) {
			UInt32 value = (UInt32)(config.jerrycanValue + 0.5f);
			if (s_jerrycan->value.value != value) s_jerrycan->value.value = value;
		}
		//HVTorres lacks kService_Misc so BarterMenu hides MISC coolant
		if (s_torres) {
			UInt32 services = config.vendorCoolant ? s_torresServices | kServiceMisc : s_torresServices;
			if (s_torres->ai.buySellsAndServices != services) s_torres->ai.buySellsAndServices = services;
		}
	}

	static void InjectVendors()
	{
		if (s_injected) return;
		s_injected = true;
		TESForm* jerrycan = Base("DrvJerrycan");
		if (jerrycan && jerrycan->typeID == kFormType_TESObjectMISC) s_jerrycan = (TESObjectMISC*)jerrycan;
		TESForm* jerryList = Base("DrvVendorJerrycan");
		TESForm* jerryChance = Base("DrvVendorJerrycanChance");
		TESForm* coolantList = Base("DrvVendorCoolant");
		TESForm* coolantChance = Base("DrvVendorCoolantChance");
		if (!jerryList || jerryList->typeID != kFormType_TESLevItem
			|| !jerryChance || jerryChance->typeID != kFormType_TESGlobal
			|| !coolantList || coolantList->typeID != kFormType_TESLevItem
			|| !coolantChance || coolantChance->typeID != kFormType_TESGlobal) {
			Log("world supplies: vendor LVLI/GLOB forms missing from ESM, vendor injection skipped");
			return;
		}
		s_jerryChance = (TESGlobal*)jerryChance;
		s_coolantChance = (TESGlobal*)coolantChance;

		TESForm* torres = LookupForm(kTorresNpc);
		if (torres && torres->typeID == kFormType_TESNPC) {
			s_torres = (TESNPC*)torres;
			s_torresServices = s_torres->ai.buySellsAndServices;
		}

		for (const VendorStock& stock : kVendors) {
			TESForm* form = LookupForm(stock.containerBase);
			if (!form || form->typeID != kFormType_TESObjectCONT) continue;
			AppendContainerEntry(((TESObjectCONT*)form)->container, stock.coolant ? coolantList : jerryList, stock.count);
		}
		TESForm* wingsuitList = Base("DrvVendorWingsuit");
		TESForm* gliderList = Base("DrvVendorHangGliderPack");
		for (const AerialVendorStock& stock : kAerialVendors) {
			TESForm* list = stock.wingsuit ? wingsuitList : gliderList;
			if (!list || list->typeID != kFormType_TESLevItem) continue;
			TESForm* form = LookupForm(stock.containerBase);
			if (!form || form->typeID != kFormType_TESObjectCONT) continue;
			AppendContainerEntry(((TESObjectCONT*)form)->container, list, 1);
		}
	}

	static bool Respawns(TESObjectREFR* chest)
	{
		TESForm* base = chest->baseForm;
		return base && base->typeID == kFormType_TESObjectCONT && (((TESObjectCONT*)base)->flags & kContainerRespawns);
	}

	static void StockVendors(const Config& config, double now, double respawn)
	{
		TESForm* jerry = Base("DrvJerrycan");
		TESForm* coolant = Base("DrvReactorCoolant");
		UInt8 enabled = (config.vendorJerryCans && jerry ? kKindJerry : 0) | (config.vendorCoolant && coolant ? kKindCoolant : 0);
		UInt8 migrate = enabled & ~s_vendorMigrated;
		for (unsigned i = 0; i < kVendorCount; i++) {
			const VendorStock& stock = kVendors[i];
			UInt8 kind = stock.coolant ? kKindCoolant : kKindJerry;
			TESForm* item = stock.coolant ? coolant : jerry;
			TESObjectREFR* chest = (enabled & kind) ? Ref(stock.chestRef) : nullptr;
			if (!chest || !chest->extraDataList.HasType(kXData_ExtraContainerChanges)) continue;
			//the engine never restocks a chest without the respawns flag
			bool topUp = now > 0 && !Respawns(chest);
			double& last = s_toppedUp[i];
			//a chest first seen resolved holds the engine's own roll, its interval starts there
			bool fill = (migrate & kind) || (topUp && last > 0 && (now < last || now - last >= respawn));
			if (!fill && !(topUp && last <= 0)) continue;
			if (fill && RefItemCount(chest, item) <= 0) chest->AddItem(item, nullptr, stock.count);
			if (topUp) last = now;
		}
		s_vendorMigrated |= migrate;

		TESForm* wingsuit = Base("DrvWingsuit");
		TESForm* glider = Base("DrvHangGliderPack");
		for (unsigned i = 0; i < kAerialVendorCount; i++) {
			if (s_aerialSeeded[i]) continue;
			const AerialVendorStock& stock = kAerialVendors[i];
			TESForm* item = stock.wingsuit ? wingsuit : glider;
			if (!item) continue;
			TESObjectREFR* chest = Ref(stock.chestRef);
			if (!chest || !chest->baseForm || chest->baseForm->refID != stock.containerBase) continue;
			s_aerialSeeded[i] = true;
			if (!chest->extraDataList.HasType(kXData_ExtraContainerChanges)) continue;
			if (RefItemCount(chest, item) <= 0) chest->AddItem(item, nullptr, 1);
		}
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

	void Init(const Config& config)
	{
		InjectVendors();
		SyncVendorGlobals(config);
	}

	void Update(const Config& config, float dt)
	{
		if (!s_injected) InjectVendors();
		SyncVendorGlobals(config);
		if (!std::isfinite(dt)) return;
		s_poll -= dt;
		if (s_poll > 0) return;
		s_poll = kPollSeconds;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->parentCell) return;
		Resolve();
		double now = Now();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		double respawn = RespawnDays();
		if (ui && ui->currentMode == 1) StockVendors(config, now, respawn);
		if (now <= 0) return;
		if (config.horseFeedDrops) UpdatePosts(now, respawn);
	}

	struct SupplySnapshot {
		std::vector<Post> posts;
		double toppedUp[kVendorCount];
		bool aerial[kAerialVendorCount];
		bool active, resolved;
		UInt8 migrated;
	};
	static SupplySnapshot s_before;

	void BeginLoad()
	{
		if (s_before.active) return;
		s_before.active = true;
		s_before.posts = s_posts;
		s_before.resolved = s_resolved;
		s_before.migrated = s_vendorMigrated;
		for (unsigned i = 0; i < kVendorCount; ++i) s_before.toppedUp[i] = s_toppedUp[i];
		for (unsigned i = 0; i < kAerialVendorCount; ++i) s_before.aerial[i] = s_aerialSeeded[i];
	}

	void OnPostLoad(bool succeeded)
	{
		if (!s_before.active) return;
		s_before.active = false;
		if (!succeeded) {
			s_posts.swap(s_before.posts);
			s_resolved = s_before.resolved;
			s_vendorMigrated = s_before.migrated;
			for (unsigned i = 0; i < kVendorCount; ++i) s_toppedUp[i] = s_before.toppedUp[i];
			for (unsigned i = 0; i < kAerialVendorCount; ++i) s_aerialSeeded[i] = s_before.aerial[i];
		}
		s_before.posts.clear();
	}

	void Reset()
	{
		s_posts.clear();
		for (double& last : s_toppedUp) last = 0;
		for (bool& seeded : s_aerialSeeded) seeded = false;
		s_resolved = false;
		s_vendorMigrated = 0;
		s_poll = 0;
	}

	void Save(NVSESerializationInterface* ser)
	{
		UInt32 stamped = 0;
		for (double last : s_toppedUp) stamped += last > 0;
		for (bool seeded : s_aerialSeeded) stamped += seeded;
		if ((s_posts.empty() && !s_vendorMigrated && !stamped) || !ser->OpenRecord(kRecordType, kRecordVersion)) return;
		ser->WriteRecord32((UInt32)s_posts.size());
		for (const Post& post : s_posts) {
			ser->WriteRecord32(post.refID);
			ser->WriteRecordData(&post.dropped, sizeof post.dropped);
			for (UInt32 refID : post.feed) ser->WriteRecord32(refID);
		}
		ser->WriteRecordData(&s_vendorMigrated, sizeof s_vendorMigrated);
		ser->WriteRecord32(stamped);
		for (unsigned i = 0; i < kVendorCount; i++) {
			if (s_toppedUp[i] <= 0) continue;
			ser->WriteRecord32(kVendors[i].chestRef);
			ser->WriteRecord32(kVendors[i].coolant ? 1 : 0);
			ser->WriteRecordData(&s_toppedUp[i], sizeof s_toppedUp[i]);
		}
		for (unsigned i = 0; i < kAerialVendorCount; ++i) {
			if (!s_aerialSeeded[i]) continue;
			ser->WriteRecord32(kAerialVendors[i].chestRef);
			ser->WriteRecord32(kAerialVendors[i].wingsuit ? kWingsuit : kGlider);
			double unused = 0;
			ser->WriteRecordData(&unused, sizeof unused);
		}
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		Reset();
		if ((version < 1 || version > kRecordVersion) || length < sizeof(UInt32)) return;
		UInt32 count = ser->ReadRecord32();
		UInt32 postBytes = sizeof(UInt32) + sizeof(double) + kFeedMax * sizeof(UInt32);
		if (count > 64 || length < sizeof(UInt32) + count * postBytes) return;
		UInt32 consumed = sizeof(UInt32) + count * postBytes;
		UInt32 rowBytes = 2 * sizeof(UInt32) + sizeof(double);
		if (version >= 4 && length < consumed + sizeof(UInt8) + sizeof(UInt32)) return;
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
		if (version == 3 && length >= consumed + sizeof(UInt8)) {
			UInt8 migrated = 0;
			ser->ReadRecordData(&migrated, sizeof migrated);
			s_vendorMigrated = migrated ? kKindAll : 0;
		}
		if (version >= 4) {
			UInt8 migrated = 0;
			ser->ReadRecordData(&migrated, sizeof migrated);
			UInt32 rows = ser->ReadRecord32();
			consumed += sizeof(UInt8) + sizeof(UInt32);
			if (rows > kSavedRowsMax || length != consumed + rows * rowBytes) {
				Reset();
				return;
			}
			s_vendorMigrated = migrated & kKindAll;
			for (UInt32 i = 0; i < rows; i++) {
				UInt32 saved = ser->ReadRecord32(), chest = 0;
				UInt32 kind = ser->ReadRecord32();
				double last = 0;
				ser->ReadRecordData(&last, sizeof last);
				if (!saved || !ser->ResolveRefID(saved, &chest) || !std::isfinite(last)) continue;
				if (version >= 5 && (kind == kWingsuit || kind == kGlider)) {
					for (unsigned j = 0; j < kAerialVendorCount; ++j)
						if (kAerialVendors[j].chestRef == chest && kAerialVendors[j].wingsuit == (kind == kWingsuit))
							s_aerialSeeded[j] = true;
					continue;
				}
				if (kind > 1 || last <= 0) continue;
				for (unsigned j = 0; j < kVendorCount; j++)
					if (kVendors[j].chestRef == chest && kVendors[j].coolant == (kind != 0)) s_toppedUp[j] = last;
			}
		}
		s_resolved = true;
	}
}
