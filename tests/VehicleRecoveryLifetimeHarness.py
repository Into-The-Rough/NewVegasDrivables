"""Exercise the real hull and boot recovery and the destruction callback boundary."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
core = (root / 'Drivables.cpp').read_text()
one = (root / 'drivables/OneBody.cpp').read_text()
boot = (root / 'drivables/BootAccess.cpp').read_text()
identity = (root / 'drivables/VehicleReference.h').read_text()
reset = core[core.index('void OnWorldReset(bool loadingSave)'):core.index('void SerLoad(')]
post = core[core.index('void OnPostLoad(bool succeeded)'):]
for name in ('OneBody', 'BootAccess', 'KitFits', 'WorldSupplies', 'CowboyLasso'):
    assert reset.index(name + '::BeginLoad();') < reset.index('HungParts::Reset();')
    assert name + '::OnPostLoad(succeeded);' in post
assert post.index('OneBody::OnPostLoad') < post.index('BootAccess::OnPostLoad')
assert 'TrainRuntime::OnPostLoad(succeeded);' in post
fixture = r'''
#include <atomic>
#include <cassert>
#include <cstdint>
#include <map>
#include <set>
#include <vector>
#include "drivables/VehicleRemoval.h"
#define __thiscall
#define __cdecl
using UInt32 = unsigned;
struct TESForm {
	unsigned refID;
	bool reference = false;
	bool GetIsReference() { return reference; }
	bool IsActor() { return reference && refID >= 10; }
};
struct TESObjectREFR : TESForm {
	TESForm* baseForm;
	bool deleted = false, disabled = false;
	bool IsDeleted() { return deleted; }
	bool GetDisabled() { return disabled; }
};
namespace Drivables {
TESForm base{6}, different{9}, hulk{8};
TESObjectREFR car{{1,true},&base}, wreckRef{{2,true},&hulk}, replacement{{1,true},&base};
std::map<unsigned,TESForm*> forms;
TESForm* LookupForm(unsigned id) { return forms.count(id) ? forms[id] : nullptr; }
UInt32 world;
unsigned SpawnedActorWorld() { return world; }
}
''' + identity[identity.index('namespace Drivables'):] + r'''
namespace Drivables {
namespace HullPersistence { constexpr UInt32 kRecordVersion = 4; }
namespace OneBody {
	struct State { UInt32 profileForm; float hp; };
	std::map<UInt32, State> s_hulls;
	std::set<UInt32> s_condemned;
	std::map<UInt32, float> s_doomed;
	void Reset() { s_hulls.clear(); s_condemned.clear(); s_doomed.clear(); }
	void ImportHull(UInt32 id, UInt32 profile, float hp, UInt32, UInt32) { s_hulls[id] = {profile,hp}; }
	bool IsHull(UInt32 id) { return s_hulls.count(id); }
	void ForgetHull(UInt32 id) { s_hulls.erase(id); }
''' + one[one.index('struct SavedHull'):one.index('void Reset()')] + r'''
}
namespace VehicleGarage { bool IsStored(unsigned id) { return id == 9; } }
namespace BootAccess {
	constexpr unsigned kBodies = 8;
''' + boot[boot.index('struct Body {'):boot.index('static TESObjectREFR* Hull(')] + r'''
	bool Hull(unsigned id) { return OneBody::IsHull(id); }
	bool Corpse(unsigned id) { return id == 7; }
	void Reset();
''' + boot[boot.index('static Body s_beforeLoad'):boot.index('void Save(')] + r'''
}
unsigned made, begun, marked, released, blasts;
enum Mode { Normal, Reenter, ReplaceCar, RemoveWreck, ResetWorld, DisableCallback };
Mode mode;
void HulkSwap(TESObjectREFR*);
namespace CowboyLasso {
	void OnVehicleDestroyed(unsigned id, bool) {
		assert(VehicleRemoval::Active(id) && !blasts && !made);
		++released;
		if (mode == Reenter) HulkSwap(&car);
		if (mode == ReplaceCar) forms[id] = &replacement;
		if (mode == ResetWorld) ++world;
	}
}
namespace WreckPhysics {
	struct Snapshot {};
	Snapshot Capture(TESObjectREFR*) { return {}; }
	void Begin(TESObjectREFR* ref, const Snapshot&) { assert(ref == &wreckRef); ++begun; }
}
namespace IndustrialControls { void Stop(unsigned) {} }
namespace BucketLoader { void Forget(unsigned) {} }
namespace ParkedKickFx { void Forget(unsigned) {} }
namespace VehicleFlames { void Forget(unsigned) {} }
namespace VehicleWaterRuntime { void Forget(unsigned) {} bool TakeWreckCause(unsigned) { return false; } }
namespace VehicleGarage { void MarkDestroyed(unsigned) { ++marked; } }
namespace DamageVisuals {
	void ClearEngine(TESObjectREFR*) {}
	void StopSmoke(TESObjectREFR*) {}
	void StopFlames(TESObjectREFR*) {}
	bool PlayWreckFlames(TESObjectREFR*) { return true; }
	void QueueFlames(unsigned) {}
}
struct Config { bool humanPowered = false, detonatesOnShot = false; unsigned hulkLow = 8; } cfg;
Config* ProfileForVehicle(TESObjectREFR*) { return &cfg; }
bool IsHangGlider(const Config&) { return false; }
void ParkedHullDrop(unsigned) {}
void ParkedFrozenRemove(unsigned) {}
void ForgetDoorDamage(unsigned) {}
void Log(const char*, ...) {}
std::map<unsigned,int> s_parkedPoses, s_parkedMotion, s_tyreStateMap, s_tyreLeakMap, s_tyreVisualBase;
TESObjectREFR* PlaceVehicleDeathEffect(TESObjectREFR* ref, unsigned id) {
	assert(released == 1);
	if (id == 0x000B39) {
		assert(!made && ref == &car);
		++blasts;
	} else if (mode == RemoveWreck) forms.erase(2);
	return ref;
}
unsigned SiblingFormID(TESObjectREFR*, unsigned id) { return id; }
TESObjectREFR* Place(TESObjectREFR*, TESForm*, unsigned, unsigned, unsigned, float) {
	++made;
	forms[2] = &wreckRef;
	return &wreckRef;
}
void Disable(TESObjectREFR* ref) {
	assert(ref == &car);
	car.disabled = true;
	if (mode == DisableCallback) forms.erase(2);
}
auto kAddr_PlaceAtMe = Place;
auto kAddr_RefrDisable = Disable;
''' + core[core.index('static void SwapHulkWithMotion('):core.index('//always-havok drive.')] + r'''
}
int main() {
	using namespace Drivables;
	TESObjectREFR pending{{10,true},&base}, disabled{{11,true},&base,false,true}, recycled{{10,true},&base};
	forms = {{1,&car},{8,&hulk},{10,&pending},{11,&disabled}};
	for (int mode = 0; mode < 3; ++mode) {
		OneBody::s_condemned.insert(10);
		OneBody::s_doomed[11] = 0.75f;
		OneBody::BeginLoad();
		OneBody::Reset();
		++world;
		if (mode == 2) {
			forms[10] = &recycled;
			disabled.disabled = false;
		}
		OneBody::OnPostLoad(mode == 1);
		assert(OneBody::s_condemned.count(10) == (mode == 0));
		assert(OneBody::s_doomed.count(11) == (mode == 0));
		if (!mode) assert(OneBody::s_doomed.at(11) == 0.75f);
	}
	for (bool success : {false,true}) {
		OneBody::s_hulls[1] = {6,49};
		BootAccess::s_bodies[0] = {1,7,12,0,true};
		BootAccess::s_bodies[1] = {9,8,12,0,true};
		OneBody::BeginLoad();
		BootAccess::BeginLoad();
		OneBody::Reset();
		BootAccess::Reset();
		OneBody::s_hulls[3] = {9,17};
		OneBody::OnPostLoad(success);
		BootAccess::OnPostLoad(success);
		assert(OneBody::IsHull(1) != success && OneBody::IsHull(3) == success);
		if (!success) assert(OneBody::s_hulls[1].hp == 49);
		assert(BootAccess::s_bodies[0].corpse == (success ? 0 : 7));
		assert(!BootAccess::s_bodies[0].laid);
		assert(BootAccess::s_bodies[1].corpse == (success ? 0 : 8));
	}
	OneBody::s_hulls[1] = {6,49};
	OneBody::BeginLoad();
	car.baseForm = &different;
	OneBody::OnPostLoad(false);
	assert(!OneBody::IsHull(1));
	car.baseForm = &base;
	for (auto test : {Normal, Reenter, ReplaceCar, RemoveWreck, ResetWorld, DisableCallback}) {
		mode = test;
		made = begun = marked = blasts = released = 0;
		forms[1] = &car;
		car.disabled = false;
		OneBody::s_hulls[1] = {6,49};
		HulkSwap(&car);
		assert(released == 1 && !VehicleRemoval::Active(1));
		bool retired = test != ReplaceCar && test != ResetWorld;
		assert(blasts == unsigned(retired) && made == unsigned(retired));
		assert(marked == unsigned(retired) && car.disabled == retired && !replacement.disabled);
		assert(begun == unsigned(test == Normal || test == Reenter));
	}
}
'''
with tempfile.TemporaryDirectory() as work:
    path = Path(work) / 'check.cpp'
    path.write_text(fixture)
    for flags in [['-O2'], ['-O1', '-fsanitize=address,undefined', '-no-pie']]:
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(path), '-o', str(path.with_suffix(''))], check=True)
        subprocess.run([str(path.with_suffix(''))], check=True)
print('PASS hull and boot rollback, recursive destruction and replacement during callbacks')
