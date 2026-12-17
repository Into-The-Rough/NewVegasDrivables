"""Run the dropped-pack conversion against inventory and placement callback boundaries."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/HangGlider.cpp').read_text()
assert 'TryPack(' not in source and 'HangGlider::TryPack(' not in (root / 'Drivables.cpp').read_text()
identity = (root / 'drivables/VehicleReference.h').read_text()
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct Cell { bool IsAttached() { return true; } unsigned refID = 2; void* worldSpace = this; } cell, nearby{3, &cell}, elsewhere{4};
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct TESForm {
	unsigned refID;
	bool reference = false;
	int typeID = 0;
	bool IsCreated() const { return (refID >> 24) == 0xFF; }
	bool GetIsReference() { return reference; }
};
struct TESObjectREFR : TESForm {
	TESForm* baseForm = nullptr;
	Cell* parentCell = &cell;
	NiVector3 position{}, rotation{};
	bool deleted = false, taken = false, disabled = false;
	bool IsDeleted() { return deleted; }
	bool IsTaken() { return taken || deleted; }
	bool GetDisabled() { return disabled; }
	void* GetRefNiNode() { return this; }
	struct { int count = 1; int GetCount() { return count; } } extraDataList;
};
struct PlayerCharacter : TESObjectREFR {
	static PlayerCharacter* GetSingleton();
	int picked = 0;
	bool sneak = false;
	bool IsSneaking() { return sneak; }
	bool GetDead() { return false; }
	void AddItem(TESForm*, void*, int quantity) { picked += quantity; }
	void DoActivate(TESObjectREFR* target, int count, bool) {
		assert(count == target->extraDataList.count && count > 0);
		picked += count;
		target->taken = true;
	}
} player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }

namespace Drivables {
std::map<unsigned,TESForm*> forms;
TESForm* LookupForm(unsigned id) { return forms.count(id) ? forms[id] : nullptr; }
unsigned world;
unsigned SpawnedActorWorld() { return world; }
}
''' + identity[identity.index('namespace Drivables'):] + r'''
namespace Drivables::HangGlider {
constexpr unsigned kDropQueueCap = 8, kVehicleBase = 1, kPackItemBase = 2, kAddr_PlaceAtMe = 0;
unsigned s_prefix = 0x2a000000, s_epoch, s_dropCount, s_mainThread = 1;
bool s_dropInstalled = true;
TESForm packBase{s_prefix | kPackItemBase}, gliderBase{s_prefix | kVehicleBase};
TESObjectREFR token, spawned, other;
int spawns;
enum Failure { None, Moved, Pickup, Replace, ChangeBase, ChangeCount, NoSpawn, NoMove, NoHull, Reset, DeleteGlider, DisableFails, LoseGlider, ResetOnDisable, Border, WrongWorld, Distant, PlayerMoved, PlacedPickup, Forward, NoOwner };
Failure fail;
bool SaveLoadWindowOpen() { return false; }
unsigned GetCurrentThreadId() { return 1; }
TESObjectREFR* EventReference(void* p) { return (TESObjectREFR*)p; }
namespace BoardPlacement { bool ForwardHeld() { return fail == Forward; } }
namespace VehicleServicePolicy { constexpr float kDirectHullHeadingOffset = 1.57f; }
struct { bool driving = false; struct { int phase = 0; } transition; } s_playerSession;
void Log(const char*,...) {}
void CornerMessage(const char*) {}
template<class T> T CdeclCall(unsigned,PlayerCharacter*,TESForm*,int,int,int,float) {
	++spawns;
	if (fail == NoSpawn) return nullptr;
	forms[spawned.refID] = &spawned;
	if (fail == Pickup) token.taken = true;
	if (fail == PlacedPickup) token.deleted = true;
	if (fail == PlayerMoved) player.parentCell = &nearby;
	if (fail == Moved) player.parentCell = nullptr;
	if (fail == Replace) forms[token.refID] = &other;
	return &spawned;
}
void MoveToRefRaw(TESObjectREFR* ref,PlayerCharacter*,float x,float y,float z) {
	if (fail != NoMove) ref->position = {x,y,z};
	if (fail == Reset) { ++world; ++s_epoch; }
}
void SetAngleZ(TESObjectREFR*,float,float,float) {}
constexpr UInt32 kAddr_RefrDisable = 1;
template<class T> T ThisCall(unsigned address, TESObjectREFR* ref) {
	assert(ref == &token && !ref->IsCreated());
	if (address == kAddr_RefrDisable) {
		if (fail != DisableFails) ref->disabled = true;
		if (fail == LoseGlider) spawned.deleted = true;
		if (fail == ResetOnDisable) { ++world; ++s_epoch; }
	} else {
		assert(address == 0x573F40 && ref->disabled);
		ref->disabled = false;
	}
	return T();
}
void DeleteTemporaryReference(TESObjectREFR* ref) { assert(ref->IsCreated() && ref == &token && ref->extraDataList.count == 1); ref->deleted = true; }
bool SafeDeleteSpawnedRef(TESObjectREFR* ref) { assert(ref == &spawned); ref->deleted = true; return true; }
namespace OneBody {
	bool EnsureHull(TESObjectREFR*) { return fail != NoHull; }
	void ForgetHull(unsigned) {}
	void Relocate(TESObjectREFR*,NiVector3,float) {}
	void SettleWhenConfigured(unsigned) {
		if (fail == ChangeCount) token.extraDataList.count = 4;
		if (fail == ChangeBase) token.baseForm = &gliderBase;
		if (fail == DeleteGlider) spawned.deleted = true;
	}
}
''' + source[source.index('struct PendingDrop'):source.index('struct Touchdown')] + r'''
PendingDrop s_drops[kDropQueueCap];
namespace VehicleAccess {
	unsigned retained;
	void Mounted(unsigned id) { if (fail != NoOwner) retained = id; }
	bool IsRetained(unsigned id) { return retained == id; }
	void Forget(unsigned) { retained = 0; }
}
''' + source[source.index('struct PendingAction'):source.index('static void RunAction(')] + r'''
bool ready, occupied, defer;
int mounts;
namespace VehicleAccess { const char* MountRefusal(unsigned) { return nullptr; } }
namespace VehicleGarage {
	bool Occupied(unsigned) { return occupied; }
}
namespace OneBody {
	bool ReadyForDrive(unsigned) { return ready; }
}
namespace ConfigMenu { bool IsOpen() { return false; } }
bool ConsoleIsOpen() { return false; }
struct InterfaceManager {
	unsigned currentMode = 1;
	bool pipBoyMode = false;
	static InterfaceManager* GetSingleton() { static InterfaceManager ui; return &ui; }
};
struct Config {};
Config* ProfileForVehicle(TESObjectREFR*) { static Config c; return &c; }
bool MountWaterBlocked(TESObjectREFR*, const Config&, PlayerCharacter*) { return false; }
namespace VehicleIntroduction {
	enum class Action { Board };
	bool Defer(TESObjectREFR*, Action) { return defer; }
}
void ServiceBeginMount(TESObjectREFR* ref) { assert(ref == &spawned && !ref->deleted); ++mounts; }
''' + source[source.index('static void RunAction('):source.index('void Register(')] + r'''
void Drop(Failure f, int count = 1, bool indoor = false, bool placed = false) {
	fail = f;
	spawns = 0;
	s_action.reset();
	VehicleAccess::retained = 0;
	player.picked = 0;
	player.parentCell = &cell;
	cell.worldSpace = indoor ? nullptr : &cell;
	token = {};
	token.reference = true;
	token.baseForm = &packBase;
	token.refID = placed ? (s_prefix | 0xE7E) : 0xFF000001;
	token.extraDataList.count = count;
	if (placed) token.taken = true;
	if (f == Border || f == Distant) {
		token.parentCell = &nearby;
		token.position = { -129, 150, 108 };
		if (f == Distant) token.position.x = 4096;
	}
	if (f == WrongWorld) token.parentCell = &elsewhere;
	other = token;
	spawned = {};
	spawned.reference = true;
	spawned.refID = 0xFF000002;
	spawned.baseForm = &gliderBase;
	forms = {{token.refID,&token},{packBase.refID,&packBase},{gliderBase.refID,&gliderBase}};
	void* args[] = {&player,&token};
	OnDropCallback(nullptr,args);
	OnDropCallback(nullptr,args);
	assert(s_dropCount == 1);
	DrainPackDrops();
	assert(!s_dropCount && !other.deleted);
}
}
int main() {
	using namespace Drivables::HangGlider;
	Drop(None);
	assert(spawns == 1 && token.deleted && !spawned.deleted);
	Drop(None, 1, false, true);
	assert(spawns == 1 && !token.deleted && token.disabled && token.IsTaken() && !spawned.deleted);
	for (auto f : {DisableFails, LoseGlider, NoHull}) {
		Drop(f, 1, false, true);
		assert(!token.deleted && !token.disabled && spawned.deleted);
	}
	Drop(ResetOnDisable, 1, false, true);
	assert(!token.deleted && !spawned.deleted);
	for (bool placed : {false, true}) {
		Drop(Border, 1, false, placed);
		assert(spawns == 1 && !spawned.deleted && (placed ? token.disabled : token.deleted));
		for (auto f : {WrongWorld, Distant}) {
			Drop(f, 1, false, placed);
			assert(!spawns && !token.disabled && !token.deleted);
		}
		Drop(PlayerMoved, 1, false, placed);
		assert(!token.disabled && !token.deleted && spawned.deleted);
	}
	Drop(PlacedPickup, 1, false, true);
	assert(token.deleted && !token.disabled && spawned.deleted);
	Drop(Forward);
	assert(token.deleted && !spawned.deleted && !spawned.taken && !player.picked);
	assert(s_action && s_action->glider.Get() == &spawned);
	RunAction();
	assert(s_action && mounts == 0);
	ready = true;
	RunAction();
	RunAction();
	assert(!s_action && mounts == 1 && !player.picked && !spawned.taken && !spawned.deleted);
	Drop(Forward);
	defer = true;
	RunAction();
	assert(!s_action && mounts == 1);
	Drop(Forward);
	Drivables::forms[spawned.refID] = &other;
	RunAction();
	assert(!s_action && mounts == 1);
	Drop(None);
	player.sneak = true;
	RunAction();
	assert(!s_action && !spawned.deleted && !player.picked);
	Drop(NoOwner);
	assert(!token.deleted && spawned.deleted);
	Drop(None, 0);
	assert(!spawns && !player.picked && !token.deleted);
	Drop(None, 5, true);
	assert(!spawns && player.picked == 5);
	Drop(None, 5);
	assert(player.picked == 5);
	assert(!spawns && token.taken && !token.deleted && token.extraDataList.count == 5);
	Drop(None, 1, true);
	assert(!spawns && token.taken && !token.deleted);
	for (auto f : {Moved, Pickup, Replace, ChangeBase, ChangeCount, NoMove, NoHull, DeleteGlider}) {
		Drop(f);
		assert(!token.deleted && spawned.deleted);
	}
	Drop(NoSpawn);
	assert(!token.deleted);
	Drop(Reset);
	assert(!token.deleted && !spawned.deleted);
}
'''
with tempfile.TemporaryDirectory() as work:
    path = Path(work) / 'check.cpp'
    path.write_text(fixture)
    for flags in [['-O2'], ['-O1', '-fsanitize=address,undefined', '-no-pie']]:
        subprocess.run(['g++', '-std=c++17', *flags, str(path), '-o', str(path.with_suffix(''))], check=True)
        subprocess.run([str(path.with_suffix(''))], check=True)
print('PASS glider ride queue, pack rollback, drop counts, adjacent cells, placed pickups, identity replacement and world reset')
