#!/usr/bin/env python3
"""exercise native impact acceptance and worker attribution with the actual hook bodies."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
source = (Path(__file__).resolve().parents[1] / 'drivables/ShipWeapons.cpp').read_text()
def section(first, last):
    a = source.index(first)
    return source[a:source.index(last, a)]
code = section('\tstruct Observation\n', '\n\t//the factory')
code += section('\tUInt32 ImpactSerial(', '\n\tstatic void DrainObservations(')
code += section('\tvoid NoteImpact(', '\n\tstatic void Guide(')
code += section('\tstatic UInt32 __fastcall BeginCheckExplosion(', '\n\t//a call-site hook inside CheckExplosion')
naked = section('\tstatic void __declspec(naked) CheckExplosionHook()', '\n\tstatic Explosion* __cdecl CreateExplosionHook(')
calls = [line.strip() for line in naked.splitlines() if line.strip().startswith('call ')]
assert calls == ['call BeginCheckExplosion', 'call s_checkExplosion', 'call EndCheckExplosion'], calls
code += r'''
	static void CheckExplosionHook(Projectile* p, void*, float dt)
	{
		UInt32 previous = BeginCheckExplosion(p);
		s_checkExplosion(p, dt);
		EndCheckExplosion(previous);
	}
'''
code += section('\tstatic Explosion* __cdecl CreateExplosionHook(', '\n\tbool Position(')
fixture = r'''
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <mutex>
#include <thread>
using UInt32 = uintptr_t;
using DWORD = UInt32;
#define __fastcall
#define __cdecl
constexpr int kFormType_MissileProjectile = 1;
constexpr UInt32 kFlightCount = 16;
struct Shot { UInt32 refID = 0, serial = 0; };
struct NiVector3 { float x,y,z; NiVector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){} };
struct TESObjectREFR { UInt32 refID = 0; };
struct Projectile : TESObjectREFR { int typeID = kFormType_MissileProjectile; float distTravelled = 0; };
struct BGSExplosion : TESObjectREFR {};
struct Explosion : TESObjectREFR {};
struct TESObjectCELL {};
struct ExplosionRotation { float values[9]; };
thread_local UInt32 s_exploding = 0;
DWORD GetCurrentThreadId() { return std::hash<std::thread::id>{}(std::this_thread::get_id()); }
UInt32 s_thread = GetCurrentThreadId();
std::atomic<UInt32> s_workerContactThread{0},s_workerCheckThread{0},s_workerCreateThread{0};
std::function<void(Projectile*,float)> s_checkExplosion;
std::function<Explosion*(BGSExplosion*,TESObjectREFR*,TESObjectREFR*,TESObjectCELL*,float,float,float,ExplosionRotation)> s_createExplosion;
'''
tests = r'''
int failures = 0;
void Check(bool okay, const char* name) { printf("%s %s\n", okay ? "PASS" : "FAIL", name); failures += !okay; }
int main() {
 TESObjectREFR hull{100}, other{101}, reusedHull{100}; Projectile p,q; p.refID=200; q.refID=201;
 BGSExplosion base; base.refID=300; Explosion blast; blast.refID=400;
 auto seed = [&]() {
  for (auto& o : s_observations) o=Observation();
  s_observations[0].shot={p.refID,1}; s_observations[0].identity=(UInt32)&p;
  s_observations[0].hullID=hull.refID; s_observations[0].hullIdentity=(UInt32)&hull;
  s_observations[0].clearance=1400; p.distTravelled=0;
  s_observations[1].shot={q.refID,2}; s_observations[1].identity=(UInt32)&q;
  s_exploding=0;
 };
 seed();
 Check(ImpactSerial(&p)==1 && ImpactSerial(&q)==2, "factory identities distinguish simultaneous rockets");
 Check(IgnoreLaunchContact(1,&p,&hull) && s_observations[0].launchContacts==1,
       "own launch hull rejects native AddImpact before the impact list and missile state transition");
 Check(!IgnoreLaunchContact(1,&p,&other) && !IgnoreLaunchContact(1,&p,nullptr),
       "other vehicles and landscape keep native impact and damage processing");
 Check(!IgnoreLaunchContact(1,&p,&reusedHull), "reused hull ID does not gain clearance");
 p.distTravelled=1400;
 Check(!IgnoreLaunchContact(1,&p,&hull), "own hull becomes hittable after the launch distance");
 p.distTravelled=std::numeric_limits<float>::quiet_NaN();
 Check(!IgnoreLaunchContact(1,&p,&hull), "invalid native distance does not bypass collision");
 p.distTravelled=-1;
 Check(!IgnoreLaunchContact(1,&p,&hull), "negative native distance does not bypass collision");
 Projectile replacement; replacement.refID=p.refID;
 Check(ImpactSerial(&replacement)==0 && !IgnoreLaunchContact(1,&replacement,&hull),
       "projectile ref reuse cannot inherit launch clearance");
 seed();
 std::thread worker([&] { NoteImpact(ImpactSerial(&p),101,{1,2,3},6,true); }); worker.join();
 Check(s_observations[0].contactPending && s_observations[0].hitID==101 && s_observations[0].contact.z==3,
       "accepted worker contact reaches the main-thread observation buffer");
 NoteImpact(1,102,{4,5,6},7,false);
 Check(s_observations[0].hitID==101, "another plugin's rejected impact cannot replace an accepted contact");
 seed();
 s_createExplosion=[&](auto*,auto*,auto*,auto*,float,float,float,ExplosionRotation) { return &blast; };
 s_checkExplosion=[&](Projectile*,float) { CreateExplosionHook(&base,&hull,nullptr,nullptr,1,2,3,{}); };
 std::thread rocket([&] { CheckExplosionHook(&p,nullptr,0.01f); }); rocket.join();
 Check(s_observations[0].checks==1 && s_observations[0].explosionPending && s_observations[0].explosionID==400 && !s_exploding,
       "worker check and factory use the same shot without leaking context to main");
 seed(); int nested=0;
 s_createExplosion=[&](auto*,auto*,auto*,auto*,float,float,float,ExplosionRotation) -> Explosion* {
  if (!nested++) CreateExplosionHook(&base,&hull,nullptr,nullptr,9,9,9,{});
  return &blast;
 };
 CheckExplosionHook(&p,nullptr,0.01f);
 Check(s_observations[0].explosion.x==1 && !s_observations[1].explosionPending,
       "nested unrelated factories cannot inherit the outer rocket");
 seed();
 s_createExplosion=[&](auto*,auto*,auto*,auto*,float,float,float,ExplosionRotation) { return &blast; };
 std::atomic<int> waiting{0};
 s_checkExplosion=[&](Projectile* shot,float) {
  ++waiting; while(waiting.load()!=2) std::this_thread::yield();
  CreateExplosionHook(&base,&hull,nullptr,nullptr,float(shot->refID),0,0,{});
 };
 std::thread one([&] { CheckExplosionHook(&p,nullptr,0.01f); });
 std::thread two([&] { CheckExplosionHook(&q,nullptr,0.01f); }); one.join();two.join();
 Check(s_observations[0].explosion.x==200 && s_observations[1].explosion.x==201,
       "simultaneous workers preserve separate explosion ownership");
 seed();
 s_checkExplosion=[&](Projectile*,float) { s_observations[0]=Observation(); CreateExplosionHook(&base,&hull,nullptr,nullptr,1,2,3,{}); };
 CheckExplosionHook(&p,nullptr,0.01f);
 Check(!s_observations[0].explosionPending && !s_exploding, "world reset inside original check discards stale observations");
 seed(); s_checkExplosion=[&](Projectile*,float) {};
 CheckExplosionHook(&p,nullptr,0.01f);
 Check(s_observations[0].checks==1 && !s_observations[0].explosionPending,
       "arming-distance or dud cancellation cannot manufacture an IMPACT cue");
 return failures ? 1 : 0;
}
'''
with TemporaryDirectory(prefix='drivables-missile-contact-') as folder:
    path=Path(folder)/'harness.cpp'; binary=Path(folder)/'harness'
    path.write_text(fixture+code+tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-pthread',str(path),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
