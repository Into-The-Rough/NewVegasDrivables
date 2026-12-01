#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "../drivables/VehicleServicePolicy.h"

using UInt8 = std::uint8_t;
using UInt32 = std::uint32_t;
using SInt32 = long;
constexpr unsigned kFormType_TESObjectMISC = 1;
constexpr unsigned kAVCode_Repair = 34;
struct TESWorldSpace {};
struct NiVector3 { float x = 0, y = 0, z = 0; NiVector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){} };
using Vector=NiVector3;
struct TESForm
{
	UInt32 refID = 0;
	unsigned typeID = 0;
	virtual ~TESForm() = default;
	virtual bool GetIsReference() { return false; }
};
struct TESObjectREFR : TESForm
{
	TESForm* baseForm = nullptr;
	TESWorldSpace* world = nullptr;
	Vector position, rotation;
	bool deleted = false, disabled = false, loaded = true;
	bool GetIsReference() override { return true; }
	bool IsDeleted() { return deleted; }
	bool GetDisabled() { return disabled; }
	void* GetRefNiNode() { return loaded ? this : nullptr; }
};
struct ActorValues
{
	float repair = 100;
	float GetActorValue(unsigned code) { assert(code == kAVCode_Repair); return repair; }
};
struct PlayerCharacter : TESObjectREFR
{
	static PlayerCharacter* instance;
	ActorValues avOwner;
	SInt32 tools = 5;
	static PlayerCharacter* GetSingleton() { return instance; }
	void AddItem(TESForm* item, void* extra, unsigned count);
};
PlayerCharacter* PlayerCharacter::instance;
struct MessageMenu
{
	static bool open;
	static MessageMenu* Get() { static MessageMenu menu; return open ? &menu : nullptr; }
};
bool MessageMenu::open;
struct NVSESerializationInterface
{
	std::vector<UInt32> data;
	std::size_t offset = 0;
	UInt32 signature = 0, version = 0;
	unsigned reads = 0, writes = 0;
	bool writable = true;
	bool OpenRecord(UInt32 id, UInt32 v) { signature = id; version = v; if (!writable) return false; data.clear(); return true; }
	void WriteRecord32(UInt32 value) { assert(writable); data.push_back(value); ++writes; }
	UInt32 ReadRecord32() { assert(offset < data.size()); ++reads; return data[offset++]; }
};

namespace Mock
{
	constexpr UInt8 kBuiltin = 0x21, kLong15 = 0x0F, kPatch = 0x22;
	std::map<UInt32, std::unique_ptr<TESForm>> forms;
	TESWorldSpace world, elsewhere;
	UInt32 epoch = 1, messageRef = 0;
	UInt8 button = 0xFF;
	unsigned menus = 0, removals = 0, refunds = 0, persists = 0;
	bool busy = false, showSucceeds = true;
	SInt32 removeAmount = 1;
	void (*callback)() = nullptr;
	std::function<void()> onRemove, onRefund, onAngle, onMove;
	unsigned moves=0, poses=0, angles=0, forgotten=0;
	bool groundAvailable=true;
	std::vector<std::pair<UInt32, UInt32>> queue;
	std::vector<std::string> messages;
	UInt32 Full(UInt8 mod, UInt32 local) { return (UInt32(mod) << 24) | local; }

	template<class T> T* Make(UInt32 id)
	{
		auto value = std::make_unique<T>();
		value->refID = id;
		T* result = value.get();
		forms[id] = std::move(value);
		return result;
	}
	TESForm* Lookup(UInt32 id) { auto found = forms.find(id); return found == forms.end() ? nullptr : found->second.get(); }
	TESObjectREFR* Ref(UInt32 id) { return dynamic_cast<TESObjectREFR*>(Lookup(id)); }
	bool Show(const char*, unsigned, unsigned, void (*done)(), unsigned, unsigned, unsigned, unsigned,
		const char* repair, const char* leave, void*)
	{
		assert(std::string(repair) == "Repair" && std::string(leave) == "Leave");
		++menus;
		if (!showSucceeds) return false;
		assert(!MessageMenu::open);
		MessageMenu::open = true;
		callback = done;
		return true;
	}
	void MessageCallback() { MessageMenu::open = false; }
}

void PlayerCharacter::AddItem(TESForm* item, void* extra, unsigned count)
{
	assert(this == instance && Mock::Lookup(refID) == this);
	assert(item && Mock::Lookup(item->refID) == item && !extra && count == 1);
	++Mock::refunds;
	tools += count;
	if (Mock::onRefund) { auto call = std::move(Mock::onRefund); Mock::onRefund = {}; call(); }
}
template<class R> R ThisCall(UInt32 address, TESObjectREFR* ref)
{
	assert(address == 0x575D70 && ref && Mock::Lookup(ref->refID) == ref);
	return ref->world;
}
template<class R> R ThisCall(UInt32 address, TESObjectREFR* ref, NiVector3* at)
{
	assert(address==0x575830 && ref && Mock::Lookup(ref->refID)==ref && ref->disabled && !ref->loaded);
	ref->position=*at;++Mock::poses;return R();
}
template<class R> R CdeclCall(UInt32 address, TESObjectREFR* marker)
{
	assert(address == 0x5AA5D0 || address == 0x5AA580);
	assert(marker && Mock::Lookup(marker->refID) == marker && marker->baseForm->refID == 0x34);
	Mock::queue.emplace_back(address, marker->refID);
}

namespace Drivables
{
	constexpr UInt32 kAddr_SetLocationOnReference=0x575830;
	bool RecoveryFloorAt(TESObjectREFR* ref,float x,float y,float,float* floor) {
		assert(ref && Mock::Lookup(ref->refID)==ref && x==32640 && y==17000);
		*floor=4488;return Mock::groundAvailable;
	}
	void SetAngleZ(TESObjectREFR* ref,float x,float y,float z) {
		assert(ref && Mock::Lookup(ref->refID)==ref);
		ref->rotation={x,y,z};++Mock::angles;
		if(Mock::onAngle){auto call=std::move(Mock::onAngle);Mock::onAngle={};call();}
	}
	void MoveToRef(TESObjectREFR* ref,TESObjectREFR* target,float x,float y,float z) {
		assert(ref && ref==target && Mock::Lookup(ref->refID)==ref && !ref->disabled && ref->loaded);
		ref->position={target->position.x+x,target->position.y+y,target->position.z+z};++Mock::moves;
		if(Mock::onMove){auto call=std::move(Mock::onMove);Mock::onMove={};call();}
	}
	namespace RestingVehicle { void Forget(unsigned){++Mock::forgotten;} }
	struct Config { bool worldPlacements = true, worldStreetCleaner = true, worldBucketLoader = true; };
	struct Persistent { float fuel = 81; bool coolantInitialized = false; };
	static Config config, replacement;
	static std::map<UInt32, Config*> profiles;
	static std::map<UInt32, Persistent> saved;
	static Config* persistedProfile;
	TESForm* LookupForm(UInt32 id) { return Mock::Lookup(id); }
	UInt32 SharedVehicleForm(UInt32 local) { return Mock::Full(Mock::kBuiltin, local); }
	UInt32 SpawnedActorWorld() { return Mock::epoch; }
	bool VehicleBusy(UInt32) { return Mock::busy; }
	Config* ProfileForVehicle(TESObjectREFR* ref) { auto found = profiles.find(ref->refID); return found == profiles.end() ? nullptr : found->second; }
	Persistent& Persist(UInt32 id, Config& profile) { ++Mock::persists; persistedProfile = &profile; return saved[id]; }
	SInt32 RefItemCount(PlayerCharacter* player, TESForm* item)
	{
		assert(player && player == PlayerCharacter::instance && Mock::Lookup(player->refID) == player);
		assert(item && Mock::Lookup(item->refID) == item);
		return player->tools;
	}
	void RefRemoveItem(PlayerCharacter* player, TESForm* item, unsigned count)
	{
		assert(count == 1 && RefItemCount(player, item) >= 1);
		++Mock::removals;
		player->tools -= Mock::removeAmount;
		if (Mock::onRemove) { auto call = std::move(Mock::onRemove); Mock::onRemove = {}; call(); }
	}
	void Log(const char*, ...) {}
	void CornerMessage(const char* message) { Mock::messages.emplace_back(message); }
	const unsigned kRecordTag = 'DIND';
	static constexpr UInt32 kSources[] = { 0x157C91, 0xE73A7, 0xE791A, 0xE791C, 0xE7442, 0xE7463, 0x12B677 };
	static constexpr UInt32 kBases[] = { 0, 0xE73A6, 0xE791B, 0xE791D, 0xE7443, 0xE7464, 0x12B676 };
	namespace IndustrialDiscovery
	{
		void Bind(UInt8, UInt8, UInt8);
		bool Activate(TESObjectREFR*, TESObjectREFR*);
		void Update(const Config&);
		void Save(NVSESerializationInterface*);
		void Load(NVSESerializationInterface*, UInt32, UInt32);
		void PrepareLoad();
		void OnWorldReset(bool);
		void OnPostLoad(bool);
		void ClearPersistent(bool);
		static auto kShowMessage = Mock::Show;
		static auto kMessageCallback = Mock::MessageCallback;
		static UInt32* const kMessageRef = &Mock::messageRef;
		static UInt8* const kMessageButton = &Mock::button;
		constexpr UInt32 kGetWorld = 0x575D70;
	}
}

#define INDUSTRIAL_DISCOVERY_TEST
#include "../drivables/IndustrialDiscovery.cpp"

namespace Test
{
	using namespace Drivables;
	namespace Discovery = Drivables::IndustrialDiscovery;
	struct Site { UInt32 source, base, vehicle, parent; };
	std::vector<Site> sites;
	unsigned checks;
	void Check(bool value) { ++checks; assert(value); }

	void Reset(UInt8 long15 = Mock::kLong15, UInt8 patch = Mock::kPatch)
	{
		Discovery::ClearPersistent(false);
		Discovery::OnWorldReset(false);
		Mock::forms.clear();
		Mock::queue.clear();
		Mock::messages.clear();
		Mock::menus = Mock::removals = Mock::refunds = Mock::persists = 0;
		Mock::busy = false;
		Mock::showSucceeds = true;
		Mock::removeAmount = 1;
		Mock::onRemove = Mock::onRefund = Mock::onAngle = Mock::onMove = {};
		Mock::moves=Mock::poses=Mock::angles=Mock::forgotten=0;Mock::groundAvailable=true;
		Mock::callback = nullptr;
		Mock::button = 0xFF;
		MessageMenu::open = false;
		++Mock::epoch;
		config = replacement = {};
		profiles.clear();
		saved.clear();
		persistedProfile = nullptr;
		auto player = Mock::Make<PlayerCharacter>(0x14);
		player->world = &Mock::world;
		PlayerCharacter::instance = player;
		Mock::Make<TESForm>(SharedVehicleForm(VehicleServicePolicy::kCarRepairToolsLocal))->typeID = kFormType_TESObjectMISC;
		for (UInt32 id : {0x34u, 0xD40u, 0xD42u, 0xD48u, 0xD49u})
			Mock::Make<TESForm>(id == 0x34 ? id : SharedVehicleForm(id));
		sites.clear();
		for (unsigned i = 0; i < 7; ++i)
			sites.push_back({ kSources[i], kBases[i], SharedVehicleForm(0xD50 + i * 2), SharedVehicleForm(0xD51 + i * 2) });
		sites.push_back({Mock::Full(Mock::kLong15, 0x2A50), Mock::Full(Mock::kLong15, 0x2A51), Mock::Full(Mock::kPatch, 0x800), Mock::Full(Mock::kPatch, 0x801)});
		sites.push_back({Mock::Full(Mock::kLong15, 0x78EB), Mock::Full(Mock::kLong15, 0x78EA), Mock::Full(Mock::kPatch, 0x802), Mock::Full(Mock::kPatch, 0x803)});
		for (unsigned i = 0; i < sites.size(); ++i) {
			const Site site = sites[i];
			auto source = Mock::Make<TESObjectREFR>(site.source);
			source->baseForm = LookupForm(SharedVehicleForm(i ? 0xD49 : 0xD48));
			source->world = &Mock::world;
			auto vehicle = Mock::Make<TESObjectREFR>(site.vehicle);
			vehicle->baseForm = LookupForm(SharedVehicleForm(i ? 0xD42 : 0xD40));
			vehicle->disabled = true;
			vehicle->loaded = false;
			auto parent = Mock::Make<TESObjectREFR>(site.parent);
			parent->baseForm = LookupForm(0x34);
			parent->disabled = true;
			if (site.base) Mock::Make<TESObjectREFR>(site.base);
			profiles[site.vehicle] = &config;
		}
		Discovery::Bind(Mock::kBuiltin, long15, patch);
		Discovery::Update(config);
	}

	UInt32 Bits()
	{
		NVSESerializationInterface serial;
		Discovery::Save(&serial);
		Check(serial.signature == kRecordTag && serial.version == 1 && serial.data.size() == 1);
		return serial.data[0];
	}
	void Respond(UInt8 choice = 0)
	{
		Check(MessageMenu::open && Mock::callback);
		Mock::button = choice;
		auto callback = Mock::callback;
		Mock::callback = nullptr;
		callback();
		Discovery::Update(config);
	}
	void Repair(unsigned index = 0)
	{
		Check(Discovery::Activate(Mock::Ref(sites[index].source), PlayerCharacter::instance));
		Respond();
	}
	void Unchanged()
	{
		Check(Mock::queue.empty() && !Mock::persists && Bits() == 0);
		Check(PlayerCharacter::instance->tools == 5);
	}
	void QueueFor(unsigned index)
	{
		Check(Mock::queue.size() == 2);
		Check(Mock::queue[0] == std::make_pair(UInt32(0x5AA5D0), sites[index].parent));
		Check(Mock::queue[1] == std::make_pair(UInt32(0x5AA580), sites[index].parent));
		Check(Mock::Ref(sites[index].parent)->disabled);
		Check(Mock::Ref(sites[index].vehicle)->disabled && !Mock::Ref(sites[index].source)->disabled);
	}
	void HappyPaths()
	{
		for (unsigned index = 0; index < 9; ++index) {
			Reset();
			PlayerCharacter::instance->avOwner.repair = index ? 35 : 25;
			Repair(index);
			QueueFor(index);
			Check(PlayerCharacter::instance->tools == 4 && Mock::removals == 1 && !Mock::refunds);
			Check(Mock::persists == 1 && saved[sites[index].vehicle].fuel == 0 && saved[sites[index].vehicle].coolantInitialized);
			Check(Bits() == (1u << index));
			Check(Discovery::Activate(Mock::Ref(sites[index].source), PlayerCharacter::instance));
			Check(!MessageMenu::open && Mock::removals == 1);
		}
	}
	void Gates()
	{
		for (unsigned index : {0u, 1u}) {
			Reset();
			PlayerCharacter::instance->avOwner.repair = index ? 34 : 24;
			Repair(index);
			Unchanged();
			Check(!Mock::removals);
		}
		for (unsigned gate = 0; gate < 13; ++gate) {
			Reset();
			switch (gate) {
			case 0: config.worldPlacements = false; break;
			case 1: config.worldStreetCleaner = false; break;
			case 2: Mock::Ref(sites[0].source)->position.x = 1201; break;
			case 3: Mock::Ref(sites[0].source)->world = &Mock::elsewhere; break;
			case 4: Mock::Ref(sites[0].source)->loaded = false; break;
			case 5: Mock::Ref(sites[0].vehicle)->disabled = false; break;
			case 6: Mock::Ref(sites[0].vehicle)->loaded = true; break;
			case 7: Mock::Ref(sites[0].parent)->disabled = false; break;
			case 8: Mock::busy = true; break;
			case 9: profiles.erase(sites[0].vehicle); break;
			case 10: Mock::Ref(sites[0].source)->baseForm = LookupForm(SharedVehicleForm(0xD49)); break;
			case 11: Mock::Ref(sites[0].vehicle)->baseForm = LookupForm(SharedVehicleForm(0xD42)); break;
			case 12: Mock::Ref(sites[0].parent)->baseForm = LookupForm(SharedVehicleForm(0xD40)); break;
			}
			Discovery::Update(config);
			Check(Discovery::Activate(Mock::Ref(sites[0].source), PlayerCharacter::instance));
			Check(!MessageMenu::open);
			Unchanged();
		}
		Reset();
		config.worldBucketLoader = false;
		Discovery::Update(config);
		Check(Discovery::Activate(Mock::Ref(sites[1].source), PlayerCharacter::instance));
		Check(!MessageMenu::open);
		Unchanged();
		Reset();
		PlayerCharacter::instance->tools = 0;
		Repair();
		Check(!Mock::removals && Mock::queue.empty() && Bits() == 0);
		Reset();
		LookupForm(SharedVehicleForm(VehicleServicePolicy::kCarRepairToolsLocal))->typeID = 0;
		Repair();
		Unchanged();
		Check(!Mock::removals);
		Reset();
		Check(Discovery::Activate(Mock::Ref(sites[0].source), Mock::Ref(sites[1].source)));
		Check(!MessageMenu::open);
		Unchanged();
		Reset();
		Check(Discovery::Activate(Mock::Ref(sites[0].source), PlayerCharacter::instance));
		config.worldStreetCleaner = false;
		Discovery::Update(config);
		Respond();
		Unchanged();
		Check(!Mock::removals);
		Reset();
		Check(Discovery::Activate(Mock::Ref(sites[0].source), PlayerCharacter::instance));
		Respond(1);
		Unchanged();
		Reset();
		Mock::showSucceeds = false;
		Check(Discovery::Activate(Mock::Ref(sites[0].source), PlayerCharacter::instance));
		Mock::showSucceeds = true;
		Repair();
		QueueFor(0);
		for (auto absent : {std::make_pair(Mock::kLong15, UInt8(0xFF)), std::make_pair(UInt8(0xFF), Mock::kPatch)}) {
			Reset(absent.first, absent.second);
			Check(!Discovery::Activate(Mock::Ref(sites[7].source), PlayerCharacter::instance));
			Check(!MessageMenu::open);
			Repair();
			QueueFor(0);
		}
	}
	void Callbacks()
	{
		Reset();
		Mock::onRemove = [] {
			Check(Discovery::Activate(Mock::Ref(sites[0].source), PlayerCharacter::instance));
			Check(Discovery::Activate(Mock::Ref(sites[1].source), PlayerCharacter::instance));
			Discovery::Update(config);
			Check(Mock::menus == 1 && !MessageMenu::open);
		};
		Repair();
		QueueFor(0);
		Check(Mock::removals == 1 && Mock::persists == 1 && Bits() == 1);
		for (unsigned deleted = 0; deleted < 4; ++deleted) {
			Reset();
			Mock::onRemove = [deleted] {
				const Site site = sites[1];
				UInt32 id = deleted == 0 ? site.base : deleted == 1 ? site.source : deleted == 2 ? site.vehicle : site.parent;
				Mock::forms.erase(id);
			};
			Repair(1);
			Unchanged();
			Check(Mock::removals == 1 && Mock::refunds == 1);
		}
		for (unsigned mutation = 0; mutation < 5; ++mutation) {
			Reset();
			Mock::onRemove = [mutation] {
				if (mutation == 0) profiles.erase(sites[0].vehicle);
				if (mutation == 1) PlayerCharacter::instance->avOwner.repair = 0;
				if (mutation == 2) { config.worldStreetCleaner = false; Discovery::Update(config); }
				if (mutation == 3) Mock::Ref(sites[0].vehicle)->baseForm = LookupForm(SharedVehicleForm(0xD42));
				if (mutation == 4) Discovery::Bind(Mock::kBuiltin, Mock::kLong15, Mock::kPatch);
			};
			Repair();
			Unchanged();
			Check(Mock::refunds == 1);
		}
		Reset();
		Mock::onRemove = [] { profiles[sites[0].vehicle] = &replacement; };
		Repair();
		QueueFor(0);
		Check(persistedProfile == &replacement && !Mock::refunds);
		Reset();
		Mock::removeAmount = 0;
		Repair();
		Unchanged();
		Check(Mock::removals == 1 && !Mock::refunds);
		Reset();
		Mock::onRemove = [] {
			++Mock::epoch;
			Discovery::OnWorldReset(true);
			Mock::forms.clear();
			PlayerCharacter::instance = Mock::Make<PlayerCharacter>(0x14);
			PlayerCharacter::instance->tools = 77;
		};
		Repair();
		Check(PlayerCharacter::instance->tools == 77 && !Mock::refunds && Mock::queue.empty());
		Check(Mock::messages.empty() && !Mock::persists);
		Reset();
		Mock::onRemove = [] { Mock::forms.erase(0x14); PlayerCharacter::instance = nullptr; };
		Repair();
		Check(!Mock::refunds && Mock::queue.empty() && !Mock::persists);
		Reset();
		Mock::onRemove = [] { profiles.erase(sites[0].vehicle); };
		Mock::onRefund = [] {
			++Mock::epoch;
			Mock::forms.clear();
			PlayerCharacter::instance = nullptr;
		};
		Repair();
		Check(Mock::refunds == 1 && Mock::queue.empty() && !Mock::persists && Mock::messages.empty());
		Reset();
		Check(Discovery::Activate(Mock::Ref(sites[0].source), PlayerCharacter::instance));
		Discovery::OnWorldReset(true);
		Discovery::PrepareLoad();
		Discovery::OnPostLoad(true);
		Respond();
		Unchanged();
		Check(!Mock::removals);
	}
	void Grounding()
	{
		Reset();Repair();
		auto cleaner=Mock::Ref(sites[0].vehicle);
		Check(Mock::poses==1 && Mock::angles==1 && cleaner->position.x==32640
			&& cleaner->position.y==17000 && cleaner->position.z==4489);
		Check(cleaner->disabled && !cleaner->loaded && cleaner->rotation.z==0);
		Reset();Mock::groundAvailable=false;Repair();
		Check(Mock::refunds==1 && !Mock::poses && Mock::queue.empty() && Bits()==0);
		Reset();Mock::onAngle=[](){Discovery::OnWorldReset(true);};Repair();
		Check(Mock::refunds==1 && Mock::queue.empty() && Bits()==0);
		Reset();Mock::onAngle=[](){Mock::forms.erase(sites[0].parent);};Repair();
		Check(Mock::refunds==1 && Mock::queue.empty() && Bits()==0);
		auto existing=[](){
			Reset();Repair();
			auto ref=Mock::Ref(sites[0].vehicle);ref->disabled=false;ref->loaded=true;ref->world=&Mock::world;
			ref->position={33092,16967,4583};ref->rotation={.1f,.1f,2};
			return ref;
		};
		auto poll=[](){for(int i=0;i<121;++i)Discovery::Update(config);};
		cleaner=existing();Mock::busy=true;poll();Check(!Mock::moves);Mock::busy=false;poll();
		Check(Mock::moves==1 && Mock::forgotten==1 && cleaner->position.z==4489
			&& cleaner->rotation.x==0 && cleaner->rotation.y==0 && cleaner->rotation.z==0);
		poll();Check(Mock::moves==1);
		cleaner=existing();cleaner->position.x+=500;poll();Check(!Mock::moves);
		cleaner=existing();cleaner->position.z=4488;poll();Check(!Mock::moves);
		cleaner=existing();cleaner->world=&Mock::elsewhere;poll();Check(!Mock::moves);
		cleaner=existing();Mock::onMove=[](){++Mock::epoch;};poll();Check(Mock::moves==1 && !Mock::forgotten);
		cleaner=existing();Mock::onAngle=[](){Mock::forms.erase(sites[0].vehicle);};poll();Check(!Mock::moves);
	}

	void Saves()
	{
		for (unsigned fault = 0; fault < 4; ++fault) {
			Reset();
			Discovery::OnWorldReset(true);
			Discovery::PrepareLoad();
			NVSESerializationInterface serial;
			serial.data = {fault == 2 ? 0x200u : fault == 3 ? 0xFFFFFFFFu : 0u};
			Discovery::Load(&serial, fault == 0 ? 2 : 1, fault == 1 ? 8 : 4);
			Check(serial.reads == (fault < 2 ? 0u : 1u));
			Discovery::OnPostLoad(true);
			Check(Bits() == 0xFFFFFFFF);
			Check(Discovery::Activate(Mock::Ref(sites[0].source), PlayerCharacter::instance));
			Check(!MessageMenu::open && !Mock::removals);
		}
		Reset();
		Discovery::OnWorldReset(true);
		Discovery::PrepareLoad();
		NVSESerializationInterface duplicate;
		duplicate.data = {0, 0};
		Discovery::Load(&duplicate, 1, 4);
		Discovery::Load(&duplicate, 1, 4);
		Discovery::OnPostLoad(true);
		Check(duplicate.reads == 1 && Bits() == 0xFFFFFFFF);
		Discovery::OnWorldReset(true);
		Discovery::PrepareLoad();
		NVSESerializationInterface abandoned;
		abandoned.data = {0};
		Discovery::Load(&abandoned, 1, 4);
		Discovery::OnPostLoad(false);
		Check(Bits() == 0xFFFFFFFF);
		Reset();
		Repair();
		Discovery::OnWorldReset(true);
		Discovery::PrepareLoad();
		NVSESerializationInterface pending;
		pending.data = {2};
		Discovery::Load(&pending, 1, 4);
		Discovery::OnPostLoad(false);
		Check(Bits() == 1);
		Discovery::OnWorldReset(true);
		Discovery::OnPostLoad(false);
		Check(Bits() == 1);
		Discovery::OnWorldReset(true);
		Discovery::OnPostLoad(true);
		Check(Bits() == 0);
		Discovery::OnWorldReset(true);
		Discovery::PrepareLoad();
		NVSESerializationInterface valid;
		valid.data = {0x1FF};
		Discovery::Load(&valid, 1, 4);
		Discovery::OnPostLoad(true);
		Check(Bits() == 0x1FF);
		NVSESerializationInterface rejected;
		rejected.writable = false;
		Discovery::Save(&rejected);
		Check(rejected.writes == 0);
	}
}

int main()
{
	Test::HappyPaths();
	Test::Gates();
	Test::Callbacks();
	Test::Saves();
	Test::Grounding();
	std::printf("industrial discovery: %u contract checks passed\n", Test::checks);
}
