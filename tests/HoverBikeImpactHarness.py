"""Exercise production impact feedback and landing/bailout gates without the engine."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import re
import subprocess

root = Path(__file__).resolve().parents[1]
p = argparse.ArgumentParser()
p.add_argument("--native", action="store_true")
args = p.parse_args()
source = (root / "Drivables.cpp").read_text()
start = source.index("\tstatic bool HoverBikeAbsorbsImpact()")
end = source.index("\n\tvoid PlayRandomFromFolder", start)
feedback = source[start:end]
landing = re.search(r"bool flightAbsorbed = (.*?);", source, re.S).group(1)
start = source.index("\t\tif (s_impactBailoutPending && HoverBikeAbsorbsImpact())")
end = source.index("\n\t\tif (s_impactBailoutPending ||", start)
pending = source[start:end]
assert "QueueVehicleDetonation, RespondToDrivingImpact}" in source
assert "if (!flightAbsorbed && !RespondToDrivingImpact(veh, iFrac - 0.25f))" in source

prefix = r'''
#include <algorithm>
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include <xmmintrin.h>
#include <type_traits>
#define CdeclCall NativeCdeclCall
#include "internal/base_defs.h"
#undef CdeclCall
#endif
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include <initializer_list>
#include "drivables/Config.h"
#include "drivables/RideContinuation.h"
#include "dynamics/HavokBody.h"
#include "dynamics/HoverGlide.h"
#include "camera/CameraMotionPolicy.h"
using namespace Drivables;
struct Session {
 bool passiveMotion=false, flightAuthority=true, pending=false;
};
Session player, replacement;
Session* s_cur=&player;
struct { bool active=false; } s_bailoutCoastPending;
Config s_cfg;
bool s_aiDriving=false, s_engineOn=true;
namespace EasyBikes { bool easy=false; bool Thrown(float strength) { return !easy && strength >= 0.25f; } }
float s_mountSettle=0;
#define s_impactBailoutPending (s_cur->pending)
HavokBody::PhysicalRolloverState s_hkRollover;
HoverGlide::State s_hoverGlide;
struct TESForm {};
struct AnimData {};
class BaseProcess { public: AnimData* GetAnimData() const { return nullptr; } };
class TESObjectREFR { public: bool IsActor() const { return false; } };
class Actor : public TESObjectREFR { public: BaseProcess* baseProcess=nullptr; };
struct hkpRigidBody {};
struct NiAVObject {};
TESObjectREFR vehicle, proxyRef, otherProxyRef;
hkpRigidBody body, otherBody;
NiAVObject root, otherRoot;
UInt8 worldObj=0, otherWorldObj=0;
unsigned generation=0, profileGeneration=0;
unsigned s_mountPhase=0, s_hkProxyID=0, s_hkFollowID=0;
hkpRigidBody* s_hkBody=nullptr;
NiAVObject* s_hkRoot=nullptr;
UInt8* s_hkWorldObj=nullptr;
TESObjectREFR* s_hkRef=nullptr;
bool changedResolvedBody=false;
namespace VehicleProfiles { unsigned LifetimeGeneration() { return profileGeneration; } }
//token doubles isolate the impact policy; the lifetime harness executes the actual token implementation
namespace Drivables::RideContinuation {
 Token Capture(Actor* actor,AnimData*,bool) {
  Token token;token.bank=s_cur;token.process=actor?actor->baseProcess:nullptr;return token;
 }
 bool Current(const Token& token) { return token.bank==s_cur; }
 PlayerToken CapturePlayer(TESObjectREFR* veh) {
  PlayerToken token;token.selected=s_cur==&player;token.generation=generation;token.vehicle=veh;return token;
 }
 bool CurrentPlayer(const PlayerToken& token) {
  return token.selected&&s_cur==&player&&token.generation==generation&&token.vehicle==&vehicle;
 }
}
hkpRigidBody* HkResolveBodyByID(unsigned id,UInt8** world,NiAVObject** node,TESObjectREFR** ref) {
 assert(id==s_hkProxyID);*world=s_hkWorldObj;*node=s_hkRoot;*ref=s_hkRef;
 return changedResolvedBody ? &otherBody : s_hkBody;
}
TESForm form;
bool haveForm=true, applySuccess=true, switchSession=false;
int applications=0, releases=0, impactLogs=0, mutation=0;
void Log(const char* text,...) { if(std::strstr(text,"evt: IMPACT blur")) ++impactLogs; }
void ReleaseSlowmo() { ++releases; }
TESForm* LookupForm(unsigned id) { assert(id==0x166); return haveForm ? &form : nullptr; }
template<class T> T CdeclCall(unsigned address,TESForm* imod,float strength,std::nullptr_t) {
 assert(address==0x5299A0 && imod==&form && strength>=.25f && strength<=1);
 ++applications;
 if(switchSession) s_cur=&replacement;
 switch(mutation) {
  case 1: ++generation; break;
  case 2: ++profileGeneration; break;
  case 3: ++s_mountPhase; break;
  case 4: s_bailoutCoastPending.active=true; break;
  case 5: ++s_hkProxyID; break;
  case 6: ++s_hkFollowID; break;
  case 7: s_hkBody=&otherBody; break;
  case 8: s_hkRoot=&otherRoot; break;
  case 9: s_hkWorldObj=&otherWorldObj; break;
  case 10: s_hkRef=&otherProxyRef; break;
  case 11: changedResolvedBody=true; break;
 }
 return applySuccess ? reinterpret_cast<T>(&form) : nullptr;
}
'''
test = r'''
void Reset() {
 player={}; replacement={}; s_cur=&player; s_cfg={}; s_cfg.cameraMotion=CameraMotionPolicy::kFull;
 s_bailoutCoastPending={};
 s_cfg.hoverBike=1; s_cfg.motorcycle=1; s_cfg.bicycle=1;
 s_engineOn=true; s_aiDriving=false; s_mountSettle=0;
 s_hkRollover={}; s_hoverGlide={};
 haveForm=applySuccess=true; switchSession=false; applications=releases=0;
 generation=profileGeneration=s_mountPhase=s_hkProxyID=s_hkFollowID=0;
 s_hkBody=nullptr;s_hkRoot=nullptr;s_hkWorldObj=nullptr;s_hkRef=nullptr;
 changedResolvedBody=false;impactLogs=mutation=0;
}
int main() {
 //the two logged impacts must retain the rider with or without visual feedback
 for(float impact : {.53f,.31f,1.0f}) {
  for(int mode=0;mode<5;++mode) {
   Reset();
   if(mode==1) s_cfg.impactBlur=0;
   if(mode==2) s_cfg.cameraImpactEffectsEnabled=false;
   if(mode==3) haveForm=false;
   if(mode==4) applySuccess=false;
   assert(RespondToDrivingImpact(&vehicle,impact));
   assert(!player.pending && HoverBikeAbsorbsImpact() && AbsorbsLanding());
   assert(releases==1);
   player.pending=true; FilterPending(); assert(!player.pending);
  }
 }
 Reset(); assert(RespondToDrivingImpact(&vehicle,.53f)); assert(applications==1);
 //powered flight owns protection; other exposed rides still have impact consequences
 for(int mode=0;mode<3;++mode) {
  Reset();
  if(mode==0) s_engineOn=false;
  if(mode==1) player.flightAuthority=false;
  if(mode==2) s_cfg.hoverBike=0;
  assert(!AbsorbsLanding());
  assert(RespondToDrivingImpact(&vehicle,.53f)); assert(player.pending);
  FilterPending(); assert(player.pending);
 }
 //easy roads: the hardest impact leaves an easy bike's rider in the seat
 Reset(); s_cfg.hoverBike=0; EasyBikes::easy=true; assert(RespondToDrivingImpact(&vehicle,1.0f)); assert(!player.pending);
 EasyBikes::easy=false;
 Reset(); player.flightAuthority=false; s_hoverGlide.controllerBypass=true;
 assert(AbsorbsLanding()); //legacy hover traversal protection remains
 Reset(); s_cfg.hoverBike=0; s_cfg.motorcycle=0; s_cfg.bicycle=0;
 assert(RespondToDrivingImpact(&vehicle,.53f)); assert(!player.pending);
 for(int mode=0;mode<4;++mode) {
  Reset(); s_cfg.hoverBike=0;
  if(mode==0) s_cfg.impactBlur=0;
  if(mode==1) s_cfg.cameraImpactEffectsEnabled=false;
  if(mode==2) haveForm=false;
  if(mode==3) applySuccess=false;
  assert(RespondToDrivingImpact(&vehicle,.53f)); assert(player.pending);
 }
 for(int mode=0;mode<5;++mode) {
  Reset(); s_cfg.hoverBike=0;
  if(mode==0) s_mountSettle=.1f;
  if(mode==1) s_aiDriving=true;
  if(mode==2) player.passiveMotion=true;
  if(mode==3) { s_hkRollover.active=true; s_hkRollover.blurSpent=true; }
  assert(RespondToDrivingImpact(&vehicle,mode==4 ? .24f : .53f));
  assert(!player.pending && applications==0);
 }
 Reset(); assert(RespondToDrivingImpact(&vehicle,std::numeric_limits<float>::quiet_NaN()));
 assert(!player.pending && applications==0);
 Reset(); s_cfg.hoverBike=0; assert(PulseImpactBlur(&vehicle,.53f));
 assert(!player.pending && applications==1); //visual feedback alone never ejects
 Reset(); s_cfg.hoverBike=0; switchSession=true; assert(!RespondToDrivingImpact(&vehicle,.53f));
 assert(player.pending && !replacement.pending); //no session writes after native feedback
 assert(!impactLogs);
 for(int mode=0;mode<12;++mode) {
  Reset();s_cfg.hoverBike=0;mutation=mode;
  s_hkProxyID=9;s_hkFollowID=10;s_hkBody=&body;s_hkRoot=&root;s_hkWorldObj=&worldObj;s_hkRef=&proxyRef;
  assert(RespondToDrivingImpact(&vehicle,.53f)==(mode==0));
  assert(player.pending&&!replacement.pending&&applications==1&&impactLogs==(mode==0?1:0));
 }
 puts("hoverbike impact: logged landing/wall events, power/authority gates, visual independence, pending bailout and feedback lifetime PASS");
 puts("impact policy: service/token doubles cover callback cancellation and native-body re-resolution; actual token lifetime proof is separate");
}
'''
work = root / "build/core_to_10000/impact_lifetime_20261020/hoverbike" / ("native" if args.native else "host")
work.mkdir(parents=True, exist_ok=True)
code = (prefix + "static bool AiThrowsRider(const Config&){return false;}\n" + feedback
        + "\nbool AbsorbsLanding(){const Config& c=s_cfg;return " + landing + ";}\n"
        + "void FilterPending(){" + pending + "}\n" + test)
(work / "impact.cpp").write_text(code)
with TemporaryDirectory(prefix="run-", dir=work if args.native else None) as directory:
    cpp = Path(directory) / "impact.cpp"
    cpp.write_text(code)
    def win(path):
        return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()
    modes = ([("win32", ["/O2", "/fp:precise"]), ("rtc", ["/Od", "/RTC1", "/fp:precise"])]
             if args.native else [("optimized", ["-O2"]), ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"])])
    for mode, flags in modes:
        exe = Path(directory) / (mode + (".exe" if args.native else ""))
        if args.native:
            command = subprocess.list2cmdline(["cl", "/nologo", "/std:c++17", "/EHsc", *flags, "/I" + win(root), win(cpp), "/Fe:" + win(exe)])
            bat = Path(directory) / (mode + ".bat")
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
            subprocess.run(["/mnt/c/Windows/System32/cmd.exe", "/c", win(bat)], cwd=directory, check=True)
        else:
            subprocess.run(["g++", "-std=c++17", *flags, "-I", str(root), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
