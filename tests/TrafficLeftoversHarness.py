"""Exercise the production traffic leftover ledger: removal lifetime across a save, session
holds, rider ownership release before deletion and DTLO records of both versions."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
header = (root / 'drivables/TrafficLeftovers.h').read_text()
source = (root / 'drivables/TrafficLeftovers.cpp').read_text()
strip = lambda text: '\n'.join(line for line in text.splitlines()
                               if not line.startswith('#include') and not line.startswith('#pragma'))

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
using UInt32 = unsigned;
using UInt8 = unsigned char;
enum { kFormType_TESObjectREFR = 58, kFormType_Character = 59, kFormType_Creature = 60, kFormType_TESNPC = 42 };
struct TESWorldSpace {};
struct TESObjectCELL { TESWorldSpace* worldSpace = nullptr; bool interior = false; bool IsInterior() { return interior; } };
struct NiPoint { float x = 0, y = 0, z = 0; };
struct TESForm { UInt32 refID = 0; UInt8 typeID = kFormType_TESObjectREFR; };
struct TESObjectREFR : TESForm {
	TESObjectCELL* parentCell = nullptr; NiPoint position; bool deleted = false, actor = false;
	TESForm* baseForm = nullptr; TESForm* owner = nullptr; bool persistent = false;
	bool IsDeleted() { return deleted; } TESForm* GetOwner() { return owner; }
};
class PlayerCharacter : public TESObjectREFR {};
struct GlobalValue { double data = 0; };
struct GameTimeGlobals { GlobalValue* daysPassed = nullptr; static GameTimeGlobals* Get(); };
static GlobalValue days; static GameTimeGlobals timeGlobals{ &days };
GameTimeGlobals* GameTimeGlobals::Get() { return &timeGlobals; }
struct NVSESerializationInterface {
	std::vector<unsigned char> bytes; size_t cursor = 0; UInt32 version = 0; bool opened = false;
	std::map<UInt32, UInt32> remap;
	bool OpenRecord(UInt32 type, UInt32 v) { assert(type == 'DTLO'); version = v; opened = true; bytes.clear(); return true; }
	void WriteRecordData(const void* data, UInt32 size) { auto* p = (const unsigned char*)data; bytes.insert(bytes.end(), p, p + size); }
	UInt32 ReadRecordData(void* out, UInt32 size) {
		if (cursor + size > bytes.size()) return 0;
		std::memcpy(out, bytes.data() + cursor, size); cursor += size; return size;
	}
	bool ResolveRefID(UInt32 id, UInt32* out) { auto it = remap.find(id); *out = it == remap.end() ? id : it->second; return it == remap.end() || it->second; }
};
namespace Drivables {
	enum RideState : UInt32 { kState_None = 0, kState_Wander = 3 };
	std::map<UInt32, TESObjectREFR*> forms;
	std::vector<std::string> events;
	void Event(const char* what, UInt32 id) { events.push_back(std::string(what) + ":" + std::to_string(id)); }
	TESForm* LookupForm(UInt32 id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
	template <class... A> void Log(const char*, A...) {}
	std::map<UInt32, UInt32> sessions, riders;
	UInt32 playerVehicle = 0;
	UInt32 RideStateForVehicle(UInt32 id) { return sessions.count(id) ? kState_Wander : kState_None; }
	UInt32 RideVehicleForDriver(UInt32 id) { auto it = riders.find(id); return it == riders.end() ? 0 : it->second; }
	UInt32 GetPlayerVehicle() { return playerVehicle; }
	namespace RideRequests { UInt32 pending = 0; bool Contains(UInt32 id) { return pending == id; } }
	void RetainForRetirement(TESObjectREFR* ref) { if (ref) ref->persistent = true; }
	void ReleasePersistence(TESObjectREFR* ref) { Event("unpersist", ref->refID); }
	namespace NativeOwnership { void Set(TESObjectREFR* ref, TESForm* owner) { ref->owner = owner; Event("owner", ref->refID); } }
	std::map<UInt32, bool> claimed;
	namespace RideClaims { bool PlayerClaims(unsigned long id) { return claimed[(UInt32)id]; } }
	namespace OneBody { void ForgetHull(UInt32 id) { Event("hull", id); } }
	namespace HeapWatch { unsigned expected = 0; void Expect(unsigned id) { expected = id; } }
	namespace JourneyPackages { enum class Pool { Journey, Hold, Walk }; void End(unsigned id, Pool) { Event("walkend", id); } }
	namespace SpawnSafety { UInt32 visible = 0; bool InView(TESObjectREFR* ref) { return ref && ref->refID == visible; } }
	namespace Traffic { bool gridEdge = false; template <class T> bool NearGridEdge(const T&) { return gridEdge; } }
	namespace TrafficGates { bool DespawnHeld() { return false; } }
	std::map<UInt32, bool> retained;
	namespace VehicleAccess { bool IsRetained(UInt32 id) { return retained[id]; } }
	namespace TrafficOwnership {
		bool Release(UInt32 ride, TESObjectREFR* rider, bool deleting) { Event("release", ride); assert(!rider->deleted && deleting); return true; }
		void Track(UInt32 ride, UInt32 rider) { Event("track", ride); Event("trackrider", rider); }
	}
	bool refuse = false;
	bool SafeDeleteSpawnedRef(TESObjectREFR* ref, float = 2.0f) {
		Event("delete", ref->refID);
		if (refuse) return false;
		if (!ref->actor) ref->deleted = true;
		return true;
	}
	void ForgetVehicleRef(UInt32 id) { Event("forget", id); }
}
'''

tests = r'''
using namespace Drivables;
static TESObjectCELL cell; static TESWorldSpace world; static PlayerCharacter pc;
static TESObjectREFR refs[80];
static void Fresh() {
	TrafficLeftovers::Clear(); TrafficLeftovers::Configure(3.0f);
	SpawnSafety::visible = RideRequests::pending = 0;
	forms.clear(); events.clear(); sessions.clear(); riders.clear(); retained.clear(); claimed.clear(); playerVehicle = 0; refuse = false;
	days.data = 10; cell.worldSpace = &world; pc.parentCell = &cell; pc.position = {};
	for (unsigned i = 0; i < 80; ++i) {
		refs[i] = {}; refs[i].refID = 0xFF000100 + i; refs[i].parentCell = &cell; refs[i].position.x = 100000;
		forms[refs[i].refID] = &refs[i];
	}
}
static void Tick() { TrafficLeftovers::Update(&pc, 1.0f, 5000.0f); }
static unsigned Count(const char* what, UInt32 id) {
	unsigned n = 0; std::string key = std::string(what) + ":" + std::to_string(id);
	for (auto& e : events) { n += e == key; }
	return n;
}
static NVSESerializationInterface SaveNow() {
	NVSESerializationInterface ser; TrafficLeftovers::Save(&ser, nullptr, 0); ser.cursor = 0; return ser;
}
static unsigned Restore(NVSESerializationInterface& ser) {
	ser.cursor = 0; TrafficLeftovers::Load(&ser, ser.version, (unsigned)ser.bytes.size());
	NVSESerializationInterface out; TrafficLeftovers::Save(&out, nullptr, 0);
	if (out.bytes.empty()) { return 0; }
	unsigned count; std::memcpy(&count, out.bytes.data(), 4); return count;
}

int main() {
	// a retiring rider queued for deletion stays tracked until the engine really deletes it
	Fresh();
	TESObjectREFR& rider = refs[0]; rider.actor = true; rider.typeID = kFormType_Character;
	TESObjectREFR& ride = refs[1];
	TrafficLeftovers::Add(ride.refID, TrafficLeftovers::kRetiree, true, rider.refID);
	TrafficLeftovers::Add(rider.refID, TrafficLeftovers::kRetiree, false, ride.refID);
	assert(rider.persistent && ride.persistent);
	assert(TrafficLeftovers::RideOf(rider.refID) == ride.refID && TrafficLeftovers::RideOf(ride.refID) == 0);
	Tick();
	assert(Count("delete", rider.refID) == 1 && Count("release", ride.refID) == 1);
	assert(Count("delete", ride.refID) == 1 && Count("forget", ride.refID) == 1);
	// release precedes the rider delete
	unsigned releaseAt = 0, deleteAt = 0;
	for (unsigned i = 0; i < events.size(); ++i) {
		if (events[i] == "release:" + std::to_string(ride.refID)) releaseAt = i;
		if (events[i] == "delete:" + std::to_string(rider.refID)) deleteAt = i;
	}
	assert(releaseAt < deleteAt);
	Tick(); Tick();
	assert(Count("delete", rider.refID) == 1);
	// a save inside the fuse keeps the entry with its partner, the load asks again
	NVSESerializationInterface saved = SaveNow();
	assert(saved.version == 2 && saved.bytes.size() == 4 + 18);
	TrafficLeftovers::Clear();
	assert(Restore(saved) == 1 && TrafficLeftovers::RideOf(rider.refID) == ride.refID);
	events.clear(); Tick();
	assert(Count("delete", rider.refID) == 1);
	rider.deleted = true; Tick();
	assert(Restore(saved = SaveNow()) == 0);

	Fresh(); ride.position.x = rider.position.x = 1500; rider.actor = true;
	TrafficLeftovers::Add(ride.refID, TrafficLeftovers::kAbandoned, true, rider.refID);
	TrafficLeftovers::Add(rider.refID, TrafficLeftovers::kLeftover, false, ride.refID);
	TrafficLeftovers::LetGo(ride.refID);
	TrafficLeftovers::NoteBlocking(ride.refID);
	auto duringGrace = SaveNow();
	SpawnSafety::visible = rider.refID;
	for (unsigned second = 0; second < 29; ++second) Tick();
	assert(!ride.deleted);
	SpawnSafety::visible = ride.refID; Tick(); Tick();
	assert(!ride.deleted);
	SpawnSafety::visible = rider.refID; RideRequests::pending = ride.refID; Tick();
	assert(!ride.deleted);
	RideRequests::pending = 0; Tick();
	assert(ride.deleted && Count("delete", rider.refID) == 0);

	Fresh(); ride.position.x = rider.position.x = 100; rider.actor = true;
	assert(Restore(duringGrace) == 2);
	SpawnSafety::visible = ride.refID; Tick(); assert(!ride.deleted);
	SpawnSafety::visible = rider.refID; claimed[ride.refID] = true; Tick(); assert(!ride.deleted);
	claimed.clear(); Tick(); assert(ride.deleted);

	Fresh(); ride.position.x = 1500;
	TrafficLeftovers::Add(ride.refID, TrafficLeftovers::kAbandoned, true);
	TrafficLeftovers::LetGo(ride.refID);
	TrafficLeftovers::NoteBlocking(ride.refID);
	TrafficLeftovers::Add(ride.refID, TrafficLeftovers::kLeftover, true);
	for (unsigned second = 0; second < 29; ++second) Tick();
	assert(!ride.deleted);
	Tick(); assert(ride.deleted);

	// an abandoned ride stays inside the despawn distance as a retiree does and clears once unseen past it
	Fresh(); refs[3].position.x = 4000; refs[4].position.x = 4000;
	TrafficLeftovers::Add(refs[3].refID, TrafficLeftovers::kAbandoned, true);
	TrafficLeftovers::Add(refs[4].refID, TrafficLeftovers::kRetiree, true);
	Tick();
	assert(Count("delete", refs[3].refID) == 0 && Count("delete", refs[4].refID) == 0);
	refs[3].position.x = 5500; refs[4].position.x = 5500; Tick();
	assert(Count("delete", refs[3].refID) == 1 && Count("delete", refs[4].refID) == 1);

	// under a longer despawn distance an abandoned ride still clears past its own, a retiree stays
	Fresh(); refs[3].position.x = 6000; refs[4].position.x = 6000;
	TrafficLeftovers::Add(refs[3].refID, TrafficLeftovers::kAbandoned, true);
	TrafficLeftovers::Add(refs[4].refID, TrafficLeftovers::kRetiree, true);
	TrafficLeftovers::Update(&pc, 1.0f, 10000.0f);
	assert(Count("delete", refs[3].refID) == 1 && Count("delete", refs[4].refID) == 0);
	Fresh(); refs[3].position.x = 4000;
	TrafficLeftovers::Add(refs[3].refID, TrafficLeftovers::kAbandoned, true);
	TrafficLeftovers::Update(&pc, 1.0f, 10000.0f);
	assert(Count("delete", refs[3].refID) == 0);

	// a retiree its rider then gives up on is abandoned and clears past the nearer distance, a wreck stays a wreck
	Fresh(); refs[3].position.x = 6000; refs[5].position.x = 6000;
	TrafficLeftovers::Add(refs[3].refID, TrafficLeftovers::kRetiree, true);
	TrafficLeftovers::Add(refs[5].refID, TrafficLeftovers::kLeftover, true);
	TrafficLeftovers::Update(&pc, 1.0f, 10000.0f);
	assert(Count("delete", refs[3].refID) == 0);
	TrafficLeftovers::Add(refs[3].refID, TrafficLeftovers::kAbandoned, true);
	TrafficLeftovers::Add(refs[5].refID, TrafficLeftovers::kAbandoned, true);
	TrafficLeftovers::Update(&pc, 1.0f, 10000.0f);
	assert(Count("delete", refs[3].refID) == 1 && Count("delete", refs[5].refID) == 0);

	// a retiree or an abandoned ride stopped at the loaded grid's edge goes once unseen however near, a wreck from a
	// death keeps its days
	Fresh(); refs[3].position.x = 1000; refs[4].position.x = 1000; refs[5].position.x = 1000;
	TrafficLeftovers::Add(refs[3].refID, TrafficLeftovers::kRetiree, true);
	TrafficLeftovers::Add(refs[4].refID, TrafficLeftovers::kAbandoned, true);
	TrafficLeftovers::Add(refs[5].refID, TrafficLeftovers::kLeftover, true);
	Tick(); assert(Count("delete", refs[3].refID) == 0 && Count("delete", refs[4].refID) == 0);
	Traffic::gridEdge = true; Tick(); Traffic::gridEdge = false;
	assert(Count("delete", refs[3].refID) == 1 && Count("delete", refs[4].refID) == 1 && Count("delete", refs[5].refID) == 0);

	// traffic does not outlive a load, a restored ref goes the moment it is unseen however near
	Fresh(); refs[3].position.x = 100;
	TrafficLeftovers::Add(refs[3].refID, TrafficLeftovers::kRetiree, true);
	Tick(); assert(Count("delete", refs[3].refID) == 0);
	{ NVSESerializationInterface restored = SaveNow(); TrafficLeftovers::Clear(); assert(Restore(restored) == 1); }
	events.clear(); Tick(); assert(Count("delete", refs[3].refID) == 1);
	// a restored rider's claim on its ride goes back to the ownership audit, a vehicle entry claims nothing
	Fresh(); refs[6].actor = true; refs[6].position.x = 100; refs[7].position.x = 100;
	TrafficLeftovers::Add(refs[7].refID, TrafficLeftovers::kRetiree, true, refs[6].refID);
	TrafficLeftovers::Add(refs[6].refID, TrafficLeftovers::kRetiree, false, refs[7].refID);
	{ NVSESerializationInterface restored = SaveNow(); TrafficLeftovers::Clear(); events.clear(); assert(Restore(restored) == 2); }
	assert(Count("track", refs[7].refID) == 1 && Count("trackrider", refs[6].refID) == 1 && Count("track", refs[6].refID) == 0);
	// a leftover blocking traffic goes the moment it is unseen inside the despawn distance, a wreck from a death keeps
	// its days
	Fresh(); refs[4].position.x = 1500; refs[5].position.x = 1500;
	TrafficLeftovers::Add(refs[4].refID, TrafficLeftovers::kAbandoned, true);
	TrafficLeftovers::Add(refs[5].refID, TrafficLeftovers::kLeftover, true);
	Tick(); assert(Count("delete", refs[4].refID) == 0);
	TrafficLeftovers::NoteBlocking(refs[4].refID); TrafficLeftovers::NoteBlocking(refs[5].refID);
	Tick(); assert(Count("delete", refs[4].refID) == 1 && Count("delete", refs[5].refID) == 0);
	// a dead driver's car blocking traffic stays unseen while the player is beside it looting the body, and goes once
	// the player walks off
	Fresh(); refs[4].position.x = 900; refs[5].position.x = 950; refs[5].actor = true; refs[5].typeID = kFormType_Character;
	TrafficLeftovers::Add(refs[4].refID, TrafficLeftovers::kAbandoned, true, refs[5].refID);
	TrafficLeftovers::Add(refs[5].refID, TrafficLeftovers::kLeftover, false, refs[4].refID);
	TrafficLeftovers::NoteBlocking(refs[4].refID);
	assert(TrafficLeftovers::Clearing(refs[4].refID));
	for (unsigned second = 0; second < 40; ++second) Tick();
	assert(Count("delete", refs[4].refID) == 0 && Count("delete", refs[5].refID) == 0);
	pc.position.x = -150; Tick(); assert(Count("delete", refs[4].refID) == 1 && Count("delete", refs[5].refID) == 0);
	// beside is measured to the ref itself and never past the despawn distance
	Fresh(); refs[4].position.x = 1001;
	TrafficLeftovers::Add(refs[4].refID, TrafficLeftovers::kAbandoned, true);
	TrafficLeftovers::NoteBlocking(refs[4].refID);
	Tick(); assert(Count("delete", refs[4].refID) == 1);
	Fresh(); refs[4].position.x = 700;
	TrafficLeftovers::Add(refs[4].refID, TrafficLeftovers::kAbandoned, true);
	TrafficLeftovers::NoteBlocking(refs[4].refID);
	TrafficLeftovers::Update(&pc, 1.0f, 500.0f); assert(Count("delete", refs[4].refID) == 1);
	// a blocking pair waits while the player is beside either half, a rider stood by the player keeps its ride
	Fresh(); refs[6].actor = true; refs[6].typeID = kFormType_Character; refs[6].position.x = 300; refs[7].position.x = 3000;
	TrafficLeftovers::Add(refs[7].refID, TrafficLeftovers::kRetiree, true, refs[6].refID);
	TrafficLeftovers::Add(refs[6].refID, TrafficLeftovers::kRetiree, false, refs[7].refID);
	TrafficLeftovers::NoteBlocking(refs[7].refID); TrafficLeftovers::NoteBlocking(refs[6].refID);
	Tick(); Tick(); assert(Count("delete", refs[6].refID) == 0 && Count("delete", refs[7].refID) == 0);
	refs[6].position.x = 3000; Tick();
	assert(Count("delete", refs[6].refID) == 1 && Count("delete", refs[7].refID) == 1);
	// a blocking ride in view beside the player is never removed, out of view and beside it still waits
	Fresh(); refs[4].position.x = 200;
	TrafficLeftovers::Add(refs[4].refID, TrafficLeftovers::kAbandoned, true);
	TrafficLeftovers::NoteBlocking(refs[4].refID);
	SpawnSafety::visible = refs[4].refID; Tick(); SpawnSafety::visible = 0; Tick();
	assert(Count("delete", refs[4].refID) == 0);
	// a blocking ref carried over a load is restored urgent and goes however near
	{ NVSESerializationInterface restored = SaveNow(); TrafficLeftovers::Clear(); assert(Restore(restored) == 1); }
	events.clear(); Tick(); assert(Count("delete", refs[4].refID) == 1);
	// a full list never hurries a ref already blocking, it still waits while the player is beside it
	Fresh(); days.data = 5; refs[4].position.x = 100;
	TrafficLeftovers::Add(refs[4].refID, TrafficLeftovers::kAbandoned, true);
	TrafficLeftovers::NoteBlocking(refs[4].refID);
	days.data = 10;
	for (unsigned i = 10; i < 74; ++i) TrafficLeftovers::Add(refs[i].refID, TrafficLeftovers::kLeftover, true);
	Tick(); assert(Count("delete", refs[4].refID) == 0 && Count("delete", refs[10].refID) == 1);
	// a full list that hurries one half of a blocking pair takes both however near, urgent wins
	Fresh(); days.data = 5; refs[6].actor = true; refs[6].typeID = kFormType_Character; refs[6].position.x = 100; refs[7].position.x = 100;
	TrafficLeftovers::Add(refs[7].refID, TrafficLeftovers::kRetiree, true, refs[6].refID);
	TrafficLeftovers::Add(refs[6].refID, TrafficLeftovers::kRetiree, false, refs[7].refID);
	TrafficLeftovers::NoteBlocking(refs[7].refID);
	days.data = 10;
	for (unsigned i = 10; i < 73; ++i) TrafficLeftovers::Add(refs[i].refID, TrafficLeftovers::kLeftover, true);
	Tick(); assert(Count("delete", refs[6].refID) == 1 && Count("delete", refs[7].refID) == 1);

	// a pair its trip has just let go keeps a while to be ridden off, then clears like any abandoned ride
	Fresh(); refs[3].position.x = 5500;
	TrafficLeftovers::Add(refs[3].refID, TrafficLeftovers::kAbandoned, true);
	TrafficLeftovers::LetGo(refs[3].refID);
	assert(!TrafficLeftovers::Clearing(refs[3].refID));
	Tick(); assert(Count("delete", refs[3].refID) == 0);
	for (unsigned i = 0; i < 40 && !Count("delete", refs[3].refID); ++i) Tick();
	assert(Count("delete", refs[3].refID) == 1 && TrafficLeftovers::Clearing(refs[3].refID));
	// a refused delete drops the entry instead of holding it forever
	Fresh(); refs[2].actor = true; refuse = true;
	TrafficLeftovers::Add(refs[2].refID, TrafficLeftovers::kRetiree, false);
	Tick(); refuse = false; Tick();
	assert(Count("delete", refs[2].refID) == 1 && SaveNow().bytes.empty());

	// a ref inside a ride session is never deleted, the away clock waits for the ride to end
	Fresh();
	TrafficLeftovers::Add(refs[3].refID, TrafficLeftovers::kLeftover, true, refs[4].refID);
	TrafficLeftovers::Add(refs[4].refID, TrafficLeftovers::kLeftover, false, refs[3].refID);
	refs[4].actor = true;
	sessions[refs[3].refID] = 1; riders[refs[4].refID] = refs[3].refID;
	days.data = 20; Tick();
	assert(Count("delete", refs[3].refID) == 0 && Count("delete", refs[4].refID) == 0);
	sessions.clear(); riders.clear(); playerVehicle = refs[3].refID; Tick();
	assert(Count("delete", refs[3].refID) == 0 && Count("delete", refs[4].refID) == 1);
	playerVehicle = 0; Tick();
	assert(Count("delete", refs[3].refID) == 1 && Count("forget", refs[3].refID) == 1);

	// a ride the player has claimed is never deleted mid claim, a lapsed claim lets it go
	Fresh(); TrafficLeftovers::Add(refs[7].refID, TrafficLeftovers::kRetiree, true);
	claimed[refs[7].refID] = true; Tick(); Tick();
	assert(Count("delete", refs[7].refID) == 0);
	claimed.clear(); Tick();
	assert(Count("delete", refs[7].refID) == 1);

	// a vehicle the player keeps leaves the ledger untouched
	Fresh(); retained[refs[5].refID] = true;
	TrafficLeftovers::Add(refs[5].refID, TrafficLeftovers::kRetiree, true);
	Tick(); assert(Count("delete", refs[5].refID) == 0 && SaveNow().bytes.empty());

	// a near leftover keeps its stamp, an away one goes after fLeftoverDays
	Fresh(); refs[6].position.x = 0;
	TrafficLeftovers::Add(refs[6].refID, TrafficLeftovers::kLeftover, true);
	days.data = 15; Tick(); assert(Count("delete", refs[6].refID) == 0);
	refs[6].position.x = 100000; days.data = 17; Tick(); assert(Count("delete", refs[6].refID) == 0);
	days.data = 18.1; Tick(); assert(Count("delete", refs[6].refID) == 1);

	// version 1 records load without partners, version 2 resolves them, others are refused
	Fresh();
	NVSESerializationInterface v1; v1.version = 1;
	unsigned count = 2; v1.WriteRecordData(&count, 4);
	for (unsigned i = 0; i < 2; ++i) {
		UInt32 id = refs[10 + i].refID; UInt8 kind = 0, vehicle = i == 0; double stamp = 9;
		v1.WriteRecordData(&id, 4); v1.WriteRecordData(&kind, 1); v1.WriteRecordData(&vehicle, 1); v1.WriteRecordData(&stamp, 8);
	}
	assert(Restore(v1) == 2 && TrafficLeftovers::RideOf(refs[11].refID) == 0);
	NVSESerializationInterface v2; v2.version = 2; v2.remap[refs[12].refID] = refs[13].refID;
	v2.WriteRecordData(&count, 4);
	for (unsigned i = 0; i < 2; ++i) {
		UInt32 id = refs[14 + i].refID, partner = i ? refs[12].refID : refs[15].refID; UInt8 kind = 1, vehicle = i == 0; double stamp = 9;
		v2.WriteRecordData(&id, 4); v2.WriteRecordData(&kind, 1); v2.WriteRecordData(&vehicle, 1);
		v2.WriteRecordData(&stamp, 8); v2.WriteRecordData(&partner, 4);
	}
	assert(Restore(v2) == 2 && TrafficLeftovers::RideOf(refs[15].refID) == refs[13].refID);
	NVSESerializationInterface v3 = v2; v3.version = 3; assert(Restore(v3) == 0);
	NVSESerializationInterface shortRecord = v2; shortRecord.version = 1; assert(Restore(shortRecord) == 0);
	NVSESerializationInterface gone = v2; gone.remap[refs[15].refID] = 0;
	assert(Restore(gone) == 1);

	// a version 1 rider finds its ride by the owner its base left on it, once, and releases it before its delete
	Fresh();
	TESForm riderBase, otherBase; riderBase.refID = 0xFF000900; otherBase.refID = 0x0012AB;
	TESObjectREFR& oldRider = refs[20]; oldRider.actor = true; oldRider.typeID = kFormType_Character; oldRider.baseForm = &riderBase;
	refs[21].owner = &otherBase; refs[22].owner = &riderBase; refs[23].owner = &riderBase;
	NVSESerializationInterface old; old.version = 1;
	unsigned four = 4; old.WriteRecordData(&four, 4);
	for (unsigned i = 0; i < 4; ++i) {
		UInt32 id = refs[20 + i].refID; UInt8 kind = 0, vehicle = i != 0; double stamp = 10;
		old.WriteRecordData(&id, 4); old.WriteRecordData(&kind, 1); old.WriteRecordData(&vehicle, 1); old.WriteRecordData(&stamp, 8);
	}
	assert(Restore(old) == 4);
	assert(TrafficLeftovers::RideOf(oldRider.refID) == refs[22].refID);
	assert(TrafficLeftovers::RideOf(oldRider.refID) == refs[22].refID);
	days.data = 14; Tick();
	assert(Count("release", refs[22].refID) == 1 && Count("delete", oldRider.refID) == 1);
	// the pairing is written back for the next save
	NVSESerializationInterface paired = SaveNow();
	assert(paired.version == 2);
	TrafficLeftovers::Clear(); Restore(paired);
	assert(TrafficLeftovers::RideOf(oldRider.refID) == refs[22].refID);

	// a version 1 rider whose base owns nothing in the ledger stays unpaired
	Fresh(); TESObjectREFR& lone = refs[30]; lone.actor = true; lone.typeID = kFormType_Character; lone.baseForm = &riderBase;
	refs[31].owner = &otherBase;
	TrafficLeftovers::Add(refs[31].refID, TrafficLeftovers::kLeftover, true);
	TrafficLeftovers::Add(lone.refID, TrafficLeftovers::kLeftover, false);
	assert(TrafficLeftovers::RideOf(lone.refID) == 0);

	// a recycled refid forgets its entry and every partner link to it
	Fresh(); refs[40].actor = true; refs[40].typeID = kFormType_Character;
	TrafficLeftovers::Add(refs[41].refID, TrafficLeftovers::kLeftover, true, refs[40].refID);
	TrafficLeftovers::Add(refs[40].refID, TrafficLeftovers::kLeftover, false, refs[41].refID);
	TrafficLeftovers::Forget(refs[41].refID);
	assert(TrafficLeftovers::RideOf(refs[40].refID) == 0 && SaveNow().bytes.size() == 4 + 18);
	TrafficLeftovers::Forget(refs[40].refID); TrafficLeftovers::Forget(0);
	assert(SaveNow().bytes.empty());

	// a full ledger never evicts an entry whose delete is still in flight, and never leaves a new ref untracked
	Fresh();
	for (unsigned i = 0; i < 64; ++i) {
		refs[i].actor = true; refs[i].typeID = kFormType_Character;
		TrafficLeftovers::Add(refs[i].refID, TrafficLeftovers::kRetiree, false);
	}
	Tick();
	TrafficLeftovers::Add(refs[70].refID, TrafficLeftovers::kLeftover, true);
	assert(SaveNow().bytes.size() == 4 + 65 * 18);

	// a delete that never completes stops holding its slot after the removal timeout
	for (unsigned n = 0; n < 118; ++n) Tick();
	assert(SaveNow().bytes.size() == 4 + 65 * 18);
	unsigned deletes = Count("delete", refs[0].refID);
	for (unsigned n = 0; n < 4; ++n) Tick();
	assert(SaveNow().bytes.size() == 4 + 18 && Count("delete", refs[0].refID) == deletes);
	TrafficLeftovers::Add(refs[70].refID, TrafficLeftovers::kLeftover, true);
	assert(SaveNow().bytes.size() == 4 + 18);
	//the abandoned rider leaves the persistent cell
	assert(Count("unpersist", refs[0].refID) == 1 && Count("owner", refs[0].refID) == 0);

	// an abandoned ride is left neither persistent nor owned by its rider's base, one the player took is left alone
	Fresh(); TESForm robbedBase; robbedBase.refID = 0x1532FD;
	refs[8].actor = true; refs[8].typeID = kFormType_Creature; refs[8].owner = &robbedBase;
	refs[9].actor = true; refs[9].typeID = kFormType_Creature; refs[9].owner = &robbedBase;
	TrafficLeftovers::Add(refs[8].refID, TrafficLeftovers::kRetiree, true);
	TrafficLeftovers::Add(refs[9].refID, TrafficLeftovers::kRetiree, true);
	Tick(); assert(Count("delete", refs[8].refID) == 1 && Count("delete", refs[9].refID) == 1);
	retained[refs[9].refID] = true;
	for (unsigned n = 0; n < 122; ++n) Tick();
	assert(SaveNow().bytes.empty());
	assert(Count("unpersist", refs[8].refID) == 1 && Count("owner", refs[8].refID) == 1 && !refs[8].owner);
	assert(Count("unpersist", refs[9].refID) == 0 && Count("owner", refs[9].refID) == 0 && refs[9].owner == &robbedBase);

	//overflow past 2 * kMaxEntries releases persistence on the dropped ref
	Fresh();
	TESObjectREFR extra[130];
	for (unsigned i = 0; i < 130; ++i) {
		extra[i].refID = 0xFF001000 + i; extra[i].actor = true; extra[i].typeID = kFormType_Character;
		extra[i].parentCell = &cell; extra[i].position.x = 100000; extra[i].persistent = true;
		forms[extra[i].refID] = &extra[i];
	}
	for (unsigned i = 0; i < 128; ++i)
		TrafficLeftovers::Add(extra[i].refID, TrafficLeftovers::kLeftover, false);
	TrafficLeftovers::Add(extra[128].refID, TrafficLeftovers::kLeftover, false);
	assert(Count("unpersist", extra[128].refID) == 1);
	puts("traffic leftovers: removal lifetime, blocking refs kept beside the player, urgent refs however near, save inside the fuse, refused delete, session hold, retention, away clock, DTLO v1/v2, v1 riders paired by owner, recycled ids forgotten, capacity, overflow unpersist, removal timeout and abandoned refs released passed");
}
'''

with TemporaryDirectory(prefix='traffic-leftovers-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(fixture + strip(header) + strip(source) + tests)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g', '-fsanitize=address,undefined',
                                                            '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wno-multichar', '-Wno-unused-function', *flags,
                        str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
