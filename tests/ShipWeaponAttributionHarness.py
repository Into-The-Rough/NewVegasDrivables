#!/usr/bin/env python3
"""exercise the actual beam ownership scope with native hit/lifetime contract fixtures."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
source = (Path(__file__).resolve().parents[1] / 'drivables/ShipWeapons.cpp').read_text()
start = source.index('\tstatic bool __fastcall BeamImpactsHook(')
end = source.index('\n\tstatic Actor* Target(const Flight&', start)
hook = source[start:end]
fixture = r'''
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <mutex>
#include <unordered_map>
using UInt32 = uintptr_t;
#define __fastcall
constexpr int kFormType_BeamProjectile = 1;
struct TESForm { UInt32 refID = 0; int typeID = 0; virtual bool GetIsReference() { return true; } virtual ~TESForm() = default; };
struct TESObjectREFR : TESForm {};
struct Actor : TESObjectREFR {};
struct Projectile : TESObjectREFR { TESObjectREFR* sourceRef = nullptr; bool deleted = false; bool IsDeleted() { return deleted; } };
struct Beam { UInt32 refID = 0, identity = 0, hullID = 0, hullIdentity = 0; UInt32 attackerID = 0, generation = 0, serial = 0; bool log = false; };
constexpr UInt32 kBeamCount = 64;
Beam s_beams[kBeamCount];
UInt32 s_beamGeneration = 0;
std::mutex s_beamMutex;
std::unordered_map<UInt32, TESForm*> forms;
TESForm* LookupForm(UInt32 id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
Actor* Target(UInt32 id) { return dynamic_cast<Actor*>(LookupForm(id)); }
void Log(const char*, ...) {}
std::function<bool(Projectile*)> native;
bool Original(Projectile* p) { return native(p); }
auto s_beamImpacts = Original;
'''
tests = r'''
int failures = 0;
void Check(bool okay, const char* name) { printf("%s %s\n", okay ? "PASS" : "FAIL", name); failures += !okay; }
int main() {
 TESObjectREFR hull, foreign; Actor player; Projectile beam, second;
 hull.refID = 100; player.refID = 20; foreign.refID = 300;
 beam.refID = 200; beam.typeID = kFormType_BeamProjectile;
 second.refID = 201; second.typeID = kFormType_BeamProjectile;
 auto reset = [&]() {
  forms = {{100,&hull},{20,&player},{200,&beam},{201,&second},{300,&foreign}};
  for (auto& entry : s_beams) entry = Beam();
  beam.sourceRef = &hull; beam.deleted = false; second.sourceRef = &hull;
  s_beams[0] = {beam.refID,(UInt32)&beam,hull.refID,(UInt32)&hull,player.refID,s_beamGeneration,1,false};
 };
 reset(); bool ownerSeen = false;
 native = [&](Projectile* p) { ownerSeen = p->sourceRef == &player; return true; };
 bool result = BeamImpactsHook(&beam,nullptr);
 Check(result && ownerSeen && beam.sourceRef == &hull && !s_beams[0].refID, "damage sees player; completed beam returns to hull muzzle and retires ownership");
 reset(); native = [&](Projectile* p) { return false; };
 Check(!BeamImpactsHook(&beam,nullptr) && beam.sourceRef == &hull && s_beams[0].refID == beam.refID, "no impact preserves native result and pending attribution");
 reset(); s_beams[0] = Beam(); ownerSeen = false;
 native = [&](Projectile* p) { ownerSeen = p->sourceRef == &hull; return true; };
 Check(BeamImpactsHook(&beam,nullptr) && ownerSeen && beam.sourceRef == &hull, "ordinary untracked beam is passed through unchanged");
 reset(); beam.sourceRef = &foreign; ownerSeen = false;
 native = [&](Projectile* p) { ownerSeen = p->sourceRef == &foreign; return true; };
 Check(BeamImpactsHook(&beam,nullptr) && ownerSeen && beam.sourceRef == &foreign, "source changed by another plugin is respected before damage");
 reset(); native = [&](Projectile* p) { p->sourceRef = &foreign; return true; };
 BeamImpactsHook(&beam,nullptr);
 Check(beam.sourceRef == &foreign, "source changed in hit callback is retained");
 reset(); native = [&](Projectile* p) { forms.erase(200); return true; };
 Check(BeamImpactsHook(&beam,nullptr) && !s_beams[0].refID, "deleted projectile is not dereferenced after callback");
 reset(); native = [&](Projectile* p) { forms.erase(100); return true; };
 BeamImpactsHook(&beam,nullptr);
 Check(beam.sourceRef == nullptr, "missing hull never restores a stale pointer");
 reset(); native = [&](Projectile* p) { ++s_beamGeneration; for (auto& entry : s_beams) entry = Beam(); p->sourceRef = &foreign; return true; };
 BeamImpactsHook(&beam,nullptr);
 Check(beam.sourceRef == &foreign, "world reset in callback invalidates restoration");
 reset(); native = [&](Projectile* p) { s_beams[0].serial = 2; p->sourceRef = &player; return true; };
 BeamImpactsHook(&beam,nullptr);
 Check(beam.sourceRef == &player && s_beams[0].serial == 2, "same ref ID and allocation reused by nested spawn cannot receive old restoration");
 reset(); s_beams[1] = {second.refID,(UInt32)&second,hull.refID,(UInt32)&hull,player.refID,s_beamGeneration,2,false};
 int calls = 0; bool bothOwned = true;
 native = [&](Projectile* p) { ++calls; bothOwned &= p->sourceRef == &player; if (p == &beam) BeamImpactsHook(&second,nullptr); return true; };
 BeamImpactsHook(&beam,nullptr);
 Check(calls == 2 && bothOwned && beam.sourceRef == &hull && second.sourceRef == &hull, "nested beam hits retain independent ownership and release locks before callbacks");
 reset(); forms.erase(20); ownerSeen = false;
 native = [&](Projectile* p) { ownerSeen = p->sourceRef == &hull; return true; };
 Check(BeamImpactsHook(&beam,nullptr) && ownerSeen, "missing attacker fails through to native ownership");
 return failures ? 1 : 0;
}
'''
with TemporaryDirectory(prefix='drivables-attribution-') as folder:
    path = Path(folder) / 'harness.cpp'
    binary = Path(folder) / 'harness'
    path.write_text(fixture + hook + tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-pthread',str(path),'-o',str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
