#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <thread>
#include <unordered_map>

#define __thiscall
#define __fastcall
#define TANK_FLAME_STREAM_TEST
using UInt32 = uintptr_t;
constexpr unsigned kFormType_TESObjectREFR = 1, kFormType_FlameProjectile = 2, kActor = 3;
struct NiFixedString
{
	static NiFixedString Intern(const char*) { return {}; }
};
struct NiNode;
struct NiAVObject
{
	NiNode* node = nullptr;
	NiNode* GetNiNode() { return node; }
};
struct NiNode : NiAVObject
{
	NiAVObject* child = nullptr;
	std::function<void()> onFind;
	NiAVObject* GetObjectByName(NiFixedString*) { if (onFind) onFind(); return child; }
};
class TESForm
{
public:
	UInt32 refID = 0;
	unsigned typeID = 0;
	bool IsActor() const { return typeID == kActor; }
};
class TESObjectREFR : public TESForm
{
public:
	bool deleted = false;
	NiNode* root = nullptr;
	bool IsDeleted() const { return deleted; }
	NiNode* GetNiNode_v() { return root; }
};
class Actor : public TESObjectREFR {};
class Projectile : public TESObjectREFR
{
public:
	TESForm* baseForm = nullptr;
	TESForm* sourceWeap = nullptr;
	TESObjectREFR* sourceRef = nullptr;
};
static std::unordered_map<UInt32, TESForm*> forms;
namespace Drivables
{
	TESForm* LookupForm(UInt32 id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
	void Log(const char*, ...) {}
}
static void SafeWrite32(UInt32, UInt32) { assert(false); }

#include "../drivables/TankFlameStream.cpp"

using namespace Drivables::TankFlameStream;
static unsigned impacts, updates, process3D, chainedMuzzles;
static std::function<void(Projectile*)> onImpact;
static std::function<void(Projectile*)> onUpdate;
static NiNode* observedMuzzle;
static NiNode* NativeMuzzle(TESObjectREFR*) { ++chainedMuzzles; return nullptr; }
static void NativeUpdate(Projectile* p, float) { ++updates; if (onUpdate) onUpdate(p); observedMuzzle = p->sourceRef ? MuzzleHook(p->sourceRef, nullptr) : nullptr; }
static void Native3D(Projectile* p) { ++process3D; observedMuzzle = MuzzleHook(p->sourceRef, nullptr); }
static bool NativeImpact(Projectile* p) { ++impacts; if (onImpact) onImpact(p); return true; }

int main()
{
	TESObjectREFR hull, other;
	hull.refID = 100; hull.typeID = kFormType_TESObjectREFR;
	other.refID = 101; other.typeID = kFormType_TESObjectREFR;
	Actor attacker;
	attacker.refID = 20; attacker.typeID = kActor;
	TESForm base, weapon;
	base.refID = 200; weapon.refID = 201;
	NiNode root, nozzle;
	nozzle.node = &nozzle; root.child = &nozzle; hull.root = &root;
	Projectile p;
	p.refID = 300; p.typeID = kFormType_FlameProjectile;
	p.baseForm = &base; p.sourceWeap = &weapon; p.sourceRef = &hull;
	forms = { {100, &hull}, {101, &other}, {20, &attacker}, {300, &p} };
	s_mainThread = true;
	s_update = NativeUpdate; s_process3D = Native3D; s_impact = NativeImpact; s_muzzle = NativeMuzzle;
	assert(!CanFire());
	s_ready.store(true);
	assert(CanFire());
	assert(!BeginLaunch(&hull, 999));
	assert(CanFire());
	assert(!IsSource(hull.refID, &p));
	assert(BeginLaunch(&hull, attacker.refID));
	assert(IsSource(hull.refID, &p));
	assert(!BeginLaunch(&hull, attacker.refID));
	Process3DHook(&p, nullptr);
	assert(process3D == 1 && observedMuzzle == &nozzle);
	assert(Own(&p, hull.refID, attacker.refID));
	const UInt32 serial = Snapshot(&p).serial;
	EndLaunch();
	assert(CanFire() && IsSource(hull.refID, &p));
	assert(MuzzleHook(&hull, nullptr) == nullptr);
	UpdateHook(&p, nullptr, 0.1f);
	assert(updates == 1 && observedMuzzle == &nozzle);
	assert(MuzzleHook(&hull, nullptr) == nullptr);
	Process3DHook(&p, nullptr);
	assert(process3D == 2 && observedMuzzle == &nozzle);
	onUpdate = [&](Projectile* current) {
		assert(ImpactHook(current, nullptr));
		assert(current->sourceRef == &hull);
		assert(!CanFire());
	};
	UpdateHook(&p, nullptr, 0.1f);
	assert(updates == 2 && impacts == 1 && observedMuzzle == &nozzle);
	impacts = 0;
	onUpdate = {};

	onImpact = [&](Projectile* current) {
		assert(current->sourceRef == &attacker);
		assert(IsSource(hull.refID, current));
		assert(!CanFire() && !BeginLaunch(&hull, attacker.refID));
		assert(!ImpactHook(current, nullptr));
		current->deleted = true;
		current->sourceWeap = nullptr;
		assert(!ImpactHook(current, nullptr));
		current->deleted = false;
		current->sourceWeap = &weapon;
		UpdateHook(current, nullptr, 0.1f);
		assert(updates == 2);
		std::thread worker([&] {
			assert(!CanFire());
			UpdateHook(current, nullptr, 0.1f);
			assert(!ImpactHook(current, nullptr));
		});
		worker.join();
		assert(updates == 2);
	};
	assert(ImpactHook(&p, nullptr));
	assert(impacts == 1 && p.sourceRef == &hull && CanFire());
	assert(Snapshot(&p).serial == serial);
	assert(ImpactHook(&p, nullptr));
	assert(impacts == 2 && Snapshot(&p).serial == serial);
	assert(BeginLaunch(&hull, attacker.refID));
	assert(!ImpactHook(&p, nullptr));
	assert(Own(&p, hull.refID, attacker.refID));
	assert(Snapshot(&p).serial == serial);
	EndLaunch();

	onImpact = [&](Projectile* current) { current->sourceRef = &other; };
	assert(ImpactHook(&p, nullptr));
	assert(p.sourceRef == &other);
	p.sourceRef = &hull;
	Projectile replacement = p;
	onImpact = [&](Projectile*) { forms[p.refID] = &replacement; };
	assert(ImpactHook(&p, nullptr));
	assert(p.sourceRef == &attacker && replacement.sourceRef == &hull);
	forms[p.refID] = &p; p.sourceRef = &hull;
	onImpact = [&](Projectile*) {
		Reset();
		assert(!CanFire());
		assert(!BeginLaunch(&hull, attacker.refID));
	};
	assert(ImpactHook(&p, nullptr));
	assert(p.sourceRef == &attacker && CanFire());
	assert(!IsSource(hull.refID, &p));
	p.sourceRef = &hull;
	root.onFind = [] { Reset(); };
	assert(!BeginLaunch(&hull, attacker.refID));
	assert(CanFire());
	root.onFind = {};
	assert(BeginLaunch(&hull, attacker.refID));
	assert(Own(&p, hull.refID, attacker.refID));
	EndLaunch();
	forms.erase(hull.refID);
	assert(!IsSource(hull.refID, &p));
	TESObjectREFR replacementHull = hull;
	forms[hull.refID] = &replacementHull;
	assert(!IsSource(hull.refID, &p));
	UpdateHook(&p, nullptr, 0.1f);
	assert(p.sourceRef == nullptr);
	Reset();
	forms[hull.refID] = &hull;
	Projectile slots[kCapacity];
	for (UInt32 i = 0; i < kCapacity; ++i) {
		slots[i] = p;
		slots[i].refID = 500 + i;
		slots[i].sourceRef = &hull;
		forms[slots[i].refID] = &slots[i];
		assert(BeginLaunch(&hull, attacker.refID));
		assert(Own(&slots[i], hull.refID, attacker.refID));
		EndLaunch();
	}
	assert(!BeginLaunch(&hull, attacker.refID));
	assert(CanFire());
	slots[0].deleted = true;
	assert(BeginLaunch(&hull, attacker.refID));
	EndLaunch();
	std::puts("tank flame native-adapter lifetime and reentrancy checks passed");
}
