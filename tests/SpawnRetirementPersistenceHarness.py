"""Exercise persistence through pending actor retirement and release before deletion."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
owner = '\n'.join(line for line in (root / 'drivables/SpawnRetirement.cpp').read_text().splitlines()
                  if not line.startswith('#include'))

fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <tuple>
#include <vector>
using UInt32 = std::uint32_t;
using UInt8 = unsigned char;
#define __thiscall
#define __fastcall
#include "drivables/CombatSurrogatePolicy.h"
#include "drivables/SpawnRetirement.h"
static std::vector<std::string> events;
static void Event(const char* name, UInt32 id) { events.push_back(std::string(name) + ":" + std::to_string(id)); }
struct TESForm { UInt32 refID = 0, flags = 0; bool actor = false; bool IsActor() { return actor; } void MarkAsTemporary() { flags |= 0x4000; } };
struct Process { void* GetAnimData() { return nullptr; } };
struct TESObjectCELL;
struct TESObjectREFR : TESForm {
	TESForm* baseForm = nullptr; Process* baseProcess = nullptr; bool disabled = false, deleted = false;
	TESObjectCELL* parentCell = nullptr;
	bool GetDisabled() { return disabled; } bool IsDeleted() { return deleted; } void* GetRefNiNode() { return nullptr; }
	bool IsPersistent() { return (flags & 0x400) != 0; }
};
struct Actor : TESObjectREFR { bool isInCombat = false; Actor* combatTarget = nullptr; void StopDialogue() { Event("dialogue", refID); } void StopCombat(Actor*) { Event("combat", refID); } };
#include "tests/SpawnRetirementCellFixtures.h"
struct bhkCharacterController { struct Phantom { void* refObject; }* chrPhantom; };
struct BGSSaveLoadGame { UInt32 flags = 0; bool IsLoading() const { return (flags & 2) != 0; } static BGSSaveLoadGame* GetSingleton(); };
static BGSSaveLoadGame game;
BGSSaveLoadGame* BGSSaveLoadGame::GetSingleton() { return &game; }
struct NVSESerializationInterface { bool OpenRecord(UInt32, UInt32) { return false; } void WriteRecord32(UInt32) {} };
template <class R, class... A> R ThisCall(UInt32 address, TESObjectREFR* ref, bool persists) {
	assert(address == 0x565480 && !ref->deleted);
	if (persists) { Event("retain", ref->refID); ref->flags |= 0x400u; return; }
	Event(ref->disabled ? "persist-disabled" : "persist", ref->refID); ref->flags &= ~0x400u;
}
namespace Drivables {
	std::map<UInt32, TESForm*> forms;
	TESForm* LookupForm(UInt32 id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
	template <class... A> void Log(const char*, A...) {}
	UInt8* GetCharCtrl(Actor*) { return nullptr; }
	TESForm* replacement = nullptr;
	void ForgetVehicleRef(UInt32 id) {
		Event("forget", id);
		if (replacement) forms[id] = replacement;
	}
	namespace MountProxyPair { void Unbind(UInt32) {} }
	void CombatSurrogateDeletionSubmitted(const CombatSurrogatePolicy::Identity&) {}
	bool InConversationWith(Actor*) { return false; }
	void DeleteTemporaryReference(TESObjectREFR* ref) { assert(!ref->IsPersistent()); ref->deleted = true; Event("delete", ref->refID); }
	void __fastcall Disable(TESObjectREFR* ref) { Event("disable", ref->refID); ref->disabled = true; ref->baseProcess = nullptr; }
	const uintptr_t kAddr_RefrDisable = (uintptr_t)&Disable;
}
'''

tests = r'''
using namespace Drivables;
int main() {
	TESForm base; base.refID = 0xA0; Process process;
	TESObjectREFR crate; crate.refID = 0xFF000001; crate.flags = 0x400;
	forms[crate.refID] = &crate;
	assert(SafeDeleteSpawnedRef(&crate) && crate.deleted && events[1] == "persist:4278190081");
	events.clear(); TESObjectREFR plain; plain.refID = 0xFF000002;
	forms[plain.refID] = &plain;
	assert(SafeDeleteSpawnedRef(&plain) && plain.deleted && events.size() == 2);
	events.clear(); TESObjectREFR bike; bike.refID = 0xFF000005;
	forms[bike.refID] = &bike;
	RetainForRetirement(&bike); RetainForRetirement(&bike);
	assert(bike.IsPersistent() && events.size() == 1 && events[0] == "retain:4278190085");
	assert(SafeDeleteSpawnedRef(&bike) && bike.deleted && !bike.IsPersistent() && events[2] == "persist:4278190085");

	TESObjectREFR swapped;
	swapped.refID = 0xFF000006;
	swapped.flags = 0x400;
	forms[swapped.refID] = &swapped;
	replacement = &base;
	assert(!SafeDeleteSpawnedRef(&swapped) && !swapped.deleted && swapped.IsPersistent());
	replacement = nullptr;

	Actor horse; horse.refID = 0xFF000003; horse.actor = true; horse.flags = 0x400; horse.baseForm = &base; horse.baseProcess = &process;
	forms[horse.refID] = &horse; events.clear();
	assert(SafeDeleteSpawnedRef(&horse, 0.5f) && horse.IsPersistent() && horse.disabled && !horse.deleted);
	assert(events[1] == "dialogue:4278190083" && events[2] == "disable:4278190083");
	SpawnRetirement::Update(1.0f);
	assert(horse.deleted);

	Actor held; held.refID = 0xFF000004; held.actor = true; held.flags = 0x400; held.baseForm = &base; held.baseProcess = &process;
	forms[held.refID] = &held; events.clear(); game.flags = 2;
	assert(SafeDeleteSpawnedRef(&held, 0) && held.IsPersistent() && !held.disabled);
	SpawnRetirement::Update(1.0f); assert(held.IsPersistent());
	game.flags = 0; SpawnRetirement::Update(1.0f);
	assert(held.deleted && events.size() >= 3 && events[events.size() - 2] == "persist-disabled:4278190084");

	//non-0xFF world refs are never deleted or stripped of persistence
	TESObjectREFR placed; placed.refID = 0x00123456; placed.flags = 0x400;
	Actor placedActor; placedActor.refID = 0x00123457; placedActor.actor = true; placedActor.flags = 0x400;
	placedActor.baseForm = &base; placedActor.baseProcess = &process; forms[placedActor.refID] = &placedActor;
	events.clear();
	assert(!SafeDeleteSpawnedRef(&placed) && !placed.deleted && placed.IsPersistent());
	assert(!SafeDeleteSpawnedRef(&placedActor) && !placedActor.deleted && !placedActor.disabled && placedActor.IsPersistent());
	ReleasePersistence(&placed); ReleasePersistence(&placedActor);
	assert(placed.IsPersistent() && placedActor.IsPersistent() && events.empty());
	puts("spawn retirement persistence: plain refs, persistent refs, actors retained through disable, non-0xFF guard and released before delete passed");
}
'''

with TemporaryDirectory(prefix='spawn-persistence-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(fixture + owner + tests)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g', '-fsanitize=address,undefined',
                                                            '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wno-unused-function', '-Wno-multichar', '-I', str(root),
                        *flags, str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
