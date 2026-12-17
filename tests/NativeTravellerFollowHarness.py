"""Exercise native package ownership and movement handover; does not simulate navmesh."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/NativeTravellerFollow.cpp").read_text()
source = "\n".join(line for line in source.splitlines() if not line.startswith("#include"))

def block(path, signature):
    text = (root / path).read_text()
    start = text.index(signature)
    brace = text.index("{", start)
    depth = 0
    for token in re.finditer(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|[{}]', text[brace:], re.S):
        if token.group() == "{":
            depth += 1
        elif token.group() == "}":
            depth -= 1
            if not depth:
                return text[start:brace + token.end()]
    raise AssertionError(signature)

fixture = r'''
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <type_traits>
#define __fastcall
#define __cdecl
#define __thiscall
using UInt32=std::uintptr_t;using UInt8=unsigned char;
struct Vec {float x=0,y=0,z=0;};using NiVector3=Vec;
struct Cell {void* worldSpace=this;bool inside=false;bool IsInterior(){return inside;}};
struct TESForm {unsigned refID=0;virtual bool IsActor(){return false;}};
struct TESObjectREFR:TESForm {TESForm*baseForm=nullptr;Cell*parentCell=nullptr;Vec position,rotation;};
struct Actor;
struct TESPackage:TESForm {
 enum {kPackageType_Follow=1,kTargetType_Refr=0};
 struct Target {unsigned type=2;Actor*ref=nullptr;unsigned distance=0;} data;
 Target*target=&data;unsigned packageFlags=0,refs=0;bool created=false;
};
constexpr unsigned kPackageFlag_MustComplete=4,kPackageFlag_NoIdleAnims=1u<<24;
struct PackageInfo {TESPackage*package=nullptr;};
unsigned allocations=0,deletions=0,installs=0,stops=0,clears=0,lifeWrites=0,world=1,epoch=1;
bool refuse=false;
std::function<void()> beforePut,afterPut;
void Drop(TESPackage*package){if(package && --package->refs==0 && package->created){++deletions;delete package;}}
void EngineClear(PackageInfo&lease){auto*package=lease.package;lease.package=nullptr;Drop(package);}
void Assign(PackageInfo&lease,TESPackage*package){if(lease.package==package)return;EngineClear(lease);lease.package=package;if(package)++package->refs;}
struct NiControllerSequence {enum {kState_Inactive=0,kState_Animating=1};unsigned state=1;float frequency=1;};
using BSAnimGroupSequence=NiControllerSequence;
struct AnimData {enum {kSequence_Movement=1};BSAnimGroupSequence*animSequence[8]={};unsigned animGroupIDs[8]={};};
struct BaseProcess {
 unsigned processLevel=0;PackageInfo stable;TESPackage*interrupt=nullptr;
 TESPackage*GetStablePackage(){return stable.package;}
 void StopStablePackage(){EngineClear(stable);}
};
struct Actor:TESObjectREFR {
 enum {kLifeState_Alive=0,kLifeState_Restrained=5,kLifeState_Unconscious=3};
 unsigned lifeState=0;bool dead=false,disabled=false,deleted=false,model=true;
 BaseProcess process;BaseProcess*baseProcess=&process;AnimData animation;
 bool IsActor()override{return true;}bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}
 bool GetDead(){return dead;}void*GetRefNiNode(){return model?this:nullptr;}AnimData*GetAnimData(){return &animation;}
 void PutCreatedPackage(TESPackage*package,bool interrupt,bool reset){
  assert(!interrupt && reset && package->refs>0);++installs;
  if(beforePut){auto run=beforePut;beforePut={};run();}
  assert(package->refs>0);
  if(!refuse)Assign(process.stable,package);
  if(afterPut){auto run=afterPut;afterPut={};run();}
  assert(package->refs>0);
 }
};
std::map<unsigned,TESForm*> forms;
TESForm*LookupForm(unsigned id){auto i=forms.find(id);return i==forms.end()?nullptr:i->second;}
template<class R>R CdeclCall(unsigned address,int type){assert(address==0x670B90 && type==1);++allocations;auto*p=new TESPackage;p->refID=0xff000000+allocations;return p;}
void ThisCall(unsigned address,PackageInfo*lease,TESPackage*package,std::nullptr_t){assert(address==0x8C6080);Assign(*lease,package);}
void ThisCall(unsigned address,PackageInfo*lease){assert(address==0x8C5EF0);EngineClear(*lease);}
void ThisCall(unsigned address,TESPackage::Target*target,int value){if(address==0x6800B0){assert(value==0);target->type=value;}else {assert(address==0x403550);target->distance=value;}}
void ThisCall(unsigned address,TESPackage::Target*target,Actor*actor){assert(address==0x680110 && target->type==0);target->ref=actor;}
void ThisCall(unsigned address,TESPackage*package,bool created){assert(address==0x674D70);package->created=created;}
void ThisCall(unsigned address,Actor*horse,int life){assert(address==0x8A1800);horse->lifeState=life;++lifeWrites;}
namespace Drivables::TravellerCrowd { struct PathHandler; }
using Handler=Drivables::TravellerCrowd::PathHandler;
unsigned crowdCalls[2]={},crowdInstalls=0,crowdRestores=0;
int failCrowd=-1;
std::function<void()> crowdCallback;
unsigned OriginalCrowd0(Handler*,float dt){assert(dt==.25f);++crowdCalls[0];if(crowdCallback){auto f=crowdCallback;crowdCallback={};f();}return 1;}
unsigned OriginalCrowd1(Handler*,float dt){assert(dt==.25f);++crowdCalls[1];return 3;}
struct CallDetour {
 UInt32 original=0;
 bool ReplaceCall(UInt32 at,UInt32 hook){
  unsigned i=at==0x9E0E11?0:1;assert(at==(i?0x9E0FCB:0x9E0E11) && hook);++crowdInstalls;
  if(int(i)==failCrowd)return false;
  original=reinterpret_cast<UInt32>(i?OriginalCrowd1:OriginalCrowd0);return true;
 }
 UInt32 GetOverwrittenAddr()const{return original;}
};
void WriteRelCall(UInt32 at,UInt32 original){assert(at==0x9E0E11 && original==reinterpret_cast<UInt32>(OriginalCrowd0));++crowdRestores;}
namespace Drivables {
#include "drivables/SessionLimits.h"
constexpr unsigned kAddr_SetLifeState=0x8A1800;
unsigned SpawnedActorWorld(){return world;}
void StopLivingMountMovement(Actor*){++stops;}
void ClearLivingMountMoveMode(Actor*){++clears;}
void Log(const char*,...){}
namespace RideContinuation {
 struct Token {Actor*actor;unsigned id,epoch;BaseProcess*process;};
 Token Capture(Actor*actor){return {actor,actor->refID,::epoch,actor->baseProcess};}
 bool Current(const Token&token){return token.epoch==::epoch && LookupForm(token.id)==token.actor && token.actor->baseProcess==token.process;}
}
}
'''
# SessionLimits already owns its namespace.
fixture = fixture.replace('#include "drivables/SessionLimits.h"', 'constexpr unsigned kMaxAiSessions=8;')
fixture += '#include "drivables/NativeTravellerFollow.h"\n'
crowd = (root / 'drivables/TravellerCrowd.cpp').read_text()
crowd = '\n'.join(line for line in crowd.splitlines() if not line.startswith('#include'))
# The Win32 build asserts +4; the host fixture has eight-byte pointers.
crowd = crowd.replace('offsetof(PathHandler, actor) == 0x04', 'offsetof(PathHandler, actor) == sizeof(void*)')
runover = block('drivables/VehicleCombat.cpp', 'void UpdateRunOver(')
# Exercise the real entry guard; reaching the remaining routine means contacts can be processed.
runover = 'bool s_aiDriving=false; unsigned runoverEntries=0; enum RunOverMode {kRunOver_Damage,kRunOver_RagdollOnly,kRunOver_Mount};\n' + runover[:runover.index('auto session = s_cur;')] + '++runoverEntries;}\n'
assert 'UpdateRunOver(' not in block('Drivables.cpp', 'static void UpdateAiLivingMount(')
assert 'UpdateRunOver(mount, dt, kRunOver_Mount)' in block('Drivables.cpp', 'static void UpdateLivingMount(')
movement = r'''
namespace Drivables {
unsigned riderID=0,companionID=0,mountID=0,vehicleBase=0,rootCalls=0;
bool IsAiRootMotionDriver(unsigned id){return id==riderID;}
bool SuppressCompanionRootMotion(unsigned id){return id==companionID;}
bool IsActiveLivingMount(unsigned id){return id==mountID;}
namespace HorseLead { bool OwnsMovement(unsigned){return false;} }
namespace CowboyLasso { bool OwnsHorseMovement(unsigned){return false;} }
bool IsWorkerVehicleBase(TESForm*base){return base && base->refID==vehicleBase;}
bool NativeRoot(UInt8*,NiVector3*delta,Actor*,UInt32,UInt32){++rootCalls;*delta={3,7,2};return true;}
auto s_originalRootMotion=&NativeRoot;
'''
movement += block('drivables/RiderAnim.cpp', 'bool __fastcall RootMotionHook(')
movement += block('drivables/VehicleWarpGuards.cpp', 'static bool __cdecl ShouldBlockEngineWarp(')
movement += '\n}\n'
tests = r'''
int main(int argc,char**argv){
 using namespace Drivables;using namespace Drivables::NativeTravellerFollow;
 if(argc>1)failCrowd=argv[1][0]-'0';
 TravellerCrowd::InitHooks();TravellerCrowd::InitHooks();
 assert(crowdInstalls==(failCrowd==0?1u:2u));
 assert(crowdRestores==(failCrowd==1?1u:0u));
 if(failCrowd>=0)return 0;
 Cell cell;Actor horse,leader,rider;horse.refID=11;leader.refID=12;rider.refID=13;
 TESForm base;base.refID=100;horse.baseForm=&base;
 for(auto*a:{&horse,&leader,&rider}){forms[a->refID]=a;a->parentCell=&cell;}
 BSAnimGroupSequence walk;walk.frequency=1.2f;horse.animation.animSequence[1]=&walk;horse.animation.animGroupIDs[1]=3;
 Frame frame;
 auto update=[&](bool hold=false){return Update(0,&horse,leader.refID,hold,1.f/60,frame);};
 auto begin=[&](){horse.lifeState=5;Begin(0,&horse);};
 auto end=[&](){End(0);horse.lifeState=0;};
 auto root=[&](Actor*actor){NiVector3 delta;assert(RootMotionHook(nullptr,nullptr,&delta,actor,0,1));return delta;};
 riderID=rider.refID;mountID=horse.refID;
 s_aiDriving=true;UpdateRunOver(&horse,.25f,kRunOver_Mount);assert(runoverEntries==0);
 s_aiDriving=false;UpdateRunOver(&horse,.25f,kRunOver_Mount);assert(runoverEntries==1);
 for(bool ai:{true,false})for(auto mode:{kRunOver_Damage,kRunOver_RagdollOnly}){
  s_aiDriving=ai;unsigned count=runoverEntries;UpdateRunOver(&horse,.25f,mode);assert(runoverEntries==count+1);
 }
 unsigned entries=runoverEntries;UpdateRunOver(nullptr,.25f,kRunOver_Mount);assert(runoverEntries==entries);
 TravellerCrowd::PathHandler horsePath{nullptr,&horse},leaderPath{nullptr,&leader},riderPath{nullptr,&rider};
 auto avoid=[&](auto*path,unsigned site){return site?TravellerCrowd::CheckActors<1>(path,nullptr,.25f):TravellerCrowd::CheckActors<0>(path,nullptr,.25f);};
 assert(avoid(&horsePath,0)==1 && avoid(&horsePath,1)==3);
 begin();assert(Active(horse.refID) && !Moving(horse.refID));assert(root(&horse).y==0);
 for(unsigned site=0;site<2;++site){
  unsigned count=crowdCalls[site];assert(avoid(&horsePath,site)==0 && crowdCalls[site]==count);
  assert(avoid(&leaderPath,site)==(site?3u:1u));assert(avoid(&riderPath,site)==(site?3u:1u));
 }
 assert(!update(true) && installs==0 && horse.lifeState==5);
 assert(!update() && horse.lifeState==0 && Moving(horse.refID));
 auto*package=horse.process.GetStablePackage();
 assert(package && package->target->ref==&leader && package->target->distance==300);
 assert(package->packageFlags&kPackageFlag_MustComplete);
 assert(package->refs==2 && installs==1 && frame.group==3 && frame.frequency==walk.frequency);
 assert(root(&horse).y==7 && root(&rider).y==0 && root(&leader).y==7);
 assert(ShouldBlockEngineWarp(&horse) && !ShouldBlockEngineWarp(&leader));
 unsigned writes=lifeWrites;
 for(int tick=0;tick<18000;++tick){assert(!update());assert(Moving(horse.refID));}
 assert(installs==1 && allocations==1 && lifeWrites==writes);
 TESPackage greeting;horse.process.interrupt=&greeting;
 assert(!update() && installs==1);horse.process.interrupt=nullptr;
 horse.rotation.z=6.27f;update();horse.rotation.z=.01f;update();assert(frame.yawRate>0 && frame.yawRate<2);
 walk.frequency=.8f;horse.animation.animGroupIDs[1]=7;assert(!update() && frame.group==7 && frame.frequency==.8f);
 assert(!update(true) && horse.lifeState==5 && !Moving(horse.refID) && root(&horse).y==0);
 assert(!update() && horse.lifeState==0 && Moving(horse.refID) && installs==1);
 BeforeSave(0);assert(!horse.process.GetStablePackage() && allocations==deletions && !Moving(horse.refID));
 assert(!update() && installs==2 && Moving(horse.refID));
 end();assert(!horse.process.GetStablePackage() && allocations==deletions && !Active(horse.refID));
 assert(avoid(&horsePath,0)==1 && avoid(&horsePath,1)==3);
 crowdCallback=[&](){Begin(0,&horse);};assert(avoid(&leaderPath,0)==1);End(0);
 assert(!ShouldBlockEngineWarp(&horse));
 begin();assert(!update());TESPackage foreign;Assign(horse.process.stable,&foreign);
 assert(update() && horse.process.GetStablePackage()==&foreign);
 end();assert(horse.process.GetStablePackage()==&foreign && allocations==deletions);horse.process.StopStablePackage();
 for(unsigned invalid=0;invalid<6;++invalid){
  begin();assert(!update());
  if(invalid==0)leader.disabled=true;if(invalid==1)leader.dead=true;if(invalid==2)horse.deleted=true;
  if(invalid==3)cell.inside=true;if(invalid==4)horse.lifeState=3;if(invalid==5)forms.erase(horse.refID);
  assert(update());end();
  leader.disabled=false;leader.dead=false;horse.deleted=false;cell.inside=false;forms[horse.refID]=&horse;
  //a removed reference's process owns its package until native process destruction.
  horse.process.StopStablePackage();assert(allocations==deletions);
 }
 for(bool before:{true,false}){
  begin();auto callback=[&](){End(0);++epoch;};if(before)beforePut=callback;else afterPut=callback;
  assert(!update());assert(!Active(horse.refID) && !horse.process.GetStablePackage() && allocations==deletions);
 }
 begin();beforePut=[&](){BeforeSave(0);};assert(!update());assert(!horse.process.GetStablePackage() && allocations==deletions);
 assert(!update() && Moving(horse.refID));end();
 begin();refuse=true;assert(update() && allocations==deletions);refuse=false;end();
 begin();beforePut=[&](){Frame nested;assert(!Update(0,&horse,leader.refID,false,.01f,nested));};
 unsigned count=installs;assert(!update() && installs==count+1);end();
 for(unsigned slot=0;slot<kMaxAiSessions;++slot){Begin(slot,&horse);assert(Active(horse.refID));End(slot);assert(!Active(horse.refID));}
 Begin(0,&horse);Reset();assert(!Active(horse.refID) && allocations==deletions);
 puts("PASS native follow: stable target/pace contract, one package for 18,000 frames, native root motion, seated rider suppression, gait observation, holds, save/reload, theft cleanup, foreign orders, invalid actors, reentry, ownership release, traveller-only crowd bypass and separate chained originals");
}
'''
with TemporaryDirectory(prefix="native-traveller-follow-") as directory:
    cpp = Path(directory) / "native.cpp"
    cpp.write_text(fixture + source + crowd + runover + movement + tests)
    for name, flags in [("release", ["-O2"]), ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-no-pie"])]:
        exe = Path(directory) / name
        subprocess.run(["g++", "-std=c++17", *flags, "-I", str(root), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
        for failed_site in ['0', '1']:
            subprocess.run([str(exe), failed_site], check=True)
