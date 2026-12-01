"""Exercise production animation retries and cleanup across native event callbacks."""
from pathlib import Path
import argparse
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
p = argparse.ArgumentParser()
p.add_argument('--preview', action='store_true')
p.add_argument('--baseline', action='store_true')
p.add_argument('--native', action='store_true')
a = p.parse_args()
WORK = ROOT / 'build/core_to_5000/rider_runtime' / ('native' if a.native else 'host')
WORK.mkdir(parents=True, exist_ok=True)

def read(name):
    path = 'drivables/' + name
    if a.baseline:
        return subprocess.check_output(['git', 'show', '7084d8f5:' + path], cwd=ROOT, text=True)
    base = ROOT / 'build/core_to_5000/rider_runtime/preview' if a.preview else ROOT
    return (base / path).read_text()

def block(s, marker):
    start = s.index(marker)
    i = s.index('{', start) + 1
    depth = 1
    while depth:
        depth += (s[i] == '{') - (s[i] == '}')
        i += 1
    return s[start:i]

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <type_traits>
#include <vector>
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include "internal/base_defs.h"
static_assert(sizeof(UInt32)==4);
#else
using UInt32=unsigned long;using UInt8=unsigned char;
#endif
#include "drivables/CarAnim.h"
struct NiFixedString {const char* value=nullptr;operator const char*()const{return value;}};
#include "drivables/CarAnimAddonAssets.h"
#include "drivables/CycleAnim.h"
#include "tests/CycleClockFixture.h"
#include "drivables/DeckAnim.h"
#include "dynamics/RiderAlignment.h"
#include "drivables/DoorAnimation.h"
struct Actor;struct AnimData;
struct Blend {struct Item {void* interpolator=nullptr;float normalizedWeight=0;};Item* interpArray=nullptr;unsigned arraySize=0,interpCount=0;void* singleInterp=nullptr;};
struct NiControllerSequence {
 enum {kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut,kState_TransSource,kState_TransDest};
 enum {kCycle_Loop,kCycle_Reverse,kCycle_Clamp};
 unsigned state=kState_Animating,cycleType=kCycle_Clamp;float frequency=1,lastTime=0,lastScaledTime=0,beginKeyTime=0,endKeyTime=.9f,weight=1;
 const char* sequenceName="fixture";
 struct Block {void* interpolator=nullptr;Blend* blendInterpolator=nullptr;unsigned blendIdx=0;};
 struct Name {const char* value=nullptr;const char* operator*()const{return value;}};
 struct Tag {Name m_kAVObjectName;};unsigned numControlledBlocks=0;Block* controlledBlocks=nullptr;Tag* idTags=nullptr;
};
using BSAnimGroupSequence=NiControllerSequence;
struct NiControllerManager {NiControllerSequence* GetSequenceByName(const char*){return nullptr;}struct Array {struct Iterator {operator bool()const{return false;}void operator++(){}NiControllerSequence* operator*(){return nullptr;}};Iterator Begin(){return {};}}sequences;};
struct TESIdleForm {UInt32 refID=0;struct {struct {const char* m_data="fixture";}nifPath;}anim;};
struct AnimIdle {TESIdleForm* idleForm=nullptr;NiControllerSequence* agSequence=nullptr;};
std::function<void()> callback;unsigned nativeCalls=0,staleCalls=0;bool invalidated=false;
void Native(){++nativeCalls;if(invalidated)++staleCalls;if(callback){auto run=callback;callback={};run();}}
struct AnimData {
 enum {kSequence_Idle=0,kSequence_Movement=1,kSequence_SpecialIdle=7};
 Actor* actor=nullptr;void* nSceneRoot=this;NiControllerManager* controllerMngr=nullptr;
 AnimIdle* idleAnim=nullptr;AnimIdle* queuedIdleAnim=nullptr;NiControllerSequence* animSequence[8]={};UInt8 noBlend=0;
 void PlayIdle(TESIdleForm*){Native();}
 void StopIdle(){Native();}
 void BlendSequence(UInt32){Native();}
};
struct BaseProcess {AnimData* data=nullptr;AnimData* GetAnimData(){return data;}void StopIdle(Actor*){Native();}};
struct Actor {UInt32 refID=14;BaseProcess* baseProcess=nullptr;};
struct PlayerCharacter:Actor {bool pcInCombat=false;AnimData* animData1stPerson=nullptr;static PlayerCharacter* singleton;static PlayerCharacter* GetSingleton(){return singleton;}};
PlayerCharacter* PlayerCharacter::singleton=nullptr;
#include "drivables/RideContinuation.h"
#include "drivables/RideControlsPolicy.h"
namespace Drivables {bool KeyHeld(UInt32){return false;}}
namespace Drivables::RideControls {bool ControlHeld(unsigned control,bool previous=false){assert(control==kActivate&&!previous);return false;}}
namespace Drivables::Dynamite {bool Busy(unsigned){return false;}}
namespace Drivables::RideContinuation {
 unsigned generation=0;
 Token Capture(Actor* actor,AnimData* animation,bool firstPerson){Token t;t.generation=generation;t.actor=actor;t.process=actor?actor->baseProcess:nullptr;t.animation=animation;t.firstPerson=firstPerson;return t;}
 bool Current(const Token& t){return t.generation==generation&&(!t.actor||(t.actor->baseProcess==t.process&&(!t.animation||(t.process&&t.actor->baseProcess->GetAnimData()==t.animation))));}
}
template<class...A>void Log(const char*,A...){}
namespace CarAnimAssets {
 const Driver* GetDriver(Handle){return nullptr;}
 const Transition* GetTransition(Handle){return nullptr;}
 const Drivables::VehicleFeatures::DriverPack* DriverDefinition(Handle){return nullptr;}
 const Drivables::VehicleFeatures::Transition* TransitionDefinition(Handle){return nullptr;}
 const NiFixedString* TransitionKey(Handle,unsigned){return nullptr;}
 bool Owns(TESIdleForm*){return false;}
}
template<class R,class...A>R ThisCall(UInt32 address,AnimData* data,A... args){

 if constexpr(sizeof...(A)==0){assert(address==0x4985F0);return R(!data->idleAnim&&!data->queuedIdleAnim);}
 assert(address==0x498670||address==0x498910);
 if constexpr(sizeof...(A)==1)if(address==0x498670)*(AnimIdle**)(args,...)=nullptr;
 Native();return R();}
'''
fixture += 'namespace IdleCleanup' + read('IdleCleanup.h').split('namespace IdleCleanup', 1)[1]
fixture += 'namespace IdleHandover' + read('IdleHandover.h').split('namespace IdleHandover', 1)[1]
for name in ['CycleAnim', 'DeckAnim', 'CarAnim']:
    source = read(name + '.cpp')
    source = source[source.index('namespace ' + name + '\n'):]
    for marker in ['static void BuildForms(', 'static void BuildTransitions(',
                   'TESIdleForm* RideForm(', 'bool Begin(Rider&', 'bool Begin(PlayerCharacter*',
                   'bool HasProfilePack(', 'bool GetTransitionProfile(', 'bool DriverClipAvailable(',
                   'bool BeginProfile(', 'bool TransitionAvailable(TESIdleForm*']:
        if marker in source:
            source = source.replace(block(source, marker), '')
    if name == 'DeckAnim':
        # the developer head trace walks scene nodes the fixture does not model
        for marker in ['struct BoneTrace', 'struct HeadTrace', 'static float TurnDegrees(', 'static bool InRoot(',
                       'static void Observe(', 'static void TraceHead(']:
            source = source.replace(block(source, marker), '')
        source = source.replace('static HeadTrace s_head;', '')
        source, calls = re.subn(r'if constexpr \(Drivables::BuildMode::Developer\)\s*if \(&r == &s_player\) TraceHead\(r, animData, dt\);', '', source)
        assert calls == 1, 'the head trace call is taken out of the fixture'
    fixture += '\n' + source
fixture += r'''
unsigned checks=0,failures=0;
void Check(bool condition,const char* path){++checks;if(!condition){++failures;std::printf("FAIL %s\n",path);}}
struct World {PlayerCharacter actor;BaseProcess process,replacement;AnimData data,other;AnimIdle idle;NiControllerSequence sequence;
 World(){callback={};nativeCalls=staleCalls=0;invalidated=false;process.data=&data;replacement.data=&other;actor.baseProcess=&process;data.actor=&actor;PlayerCharacter::singleton=&actor;idle.agSequence=&sequence;data.animSequence[7]=&sequence;}
};
TESIdleForm replacementIdle;
template<class Rider,class Call>void Invalid(Rider& rider,World& world,Call call,const char* path,unsigned mode){
 Rider after;bool seen=false;
 callback=[&](){seen=true;if(mode==0)++Drivables::RideContinuation::generation;
  if(mode==1)world.actor.baseProcess=&world.replacement;if(mode==2)world.process.data=&world.other;
  invalidated=true;rider=Rider();rider.active=true;rider.current=&replacementIdle;rider.machine.state=1;rider.requests=77;rider.retry=123;
  if constexpr(std::is_same_v<Rider,CarAnim::Rider>)rider.pack=0;
  std::memcpy(&after,&rider,sizeof rider);};
 call();Check(seen&&!std::memcmp(&rider,&after,sizeof rider)&&!staleCalls,path);
}
int main(){
 TESIdleForm cycleForms[CycleAnim::kEntryCount],deckForms[DeckAnim::kEntryCount],carForms[CarAnimPolicy::kGroupCount],transition;
 for(unsigned i=0;i<CycleAnim::kEntryCount;++i)CycleAnim::s_forms[i]=&cycleForms[i];
 for(unsigned i=0;i<DeckAnim::kEntryCount;++i)DeckAnim::s_forms[i]=&deckForms[i];
 for(unsigned i=0;i<CarAnimPolicy::kGroupCount;++i){CarAnim::s_packs[0].forms[i]=&carForms[i];CarAnim::s_packs[0].have.group[i]=true;}
 CarAnim::s_transitionForms[0][CarAnim::kTransitionMount]=&transition;
 {World w;CarAnim::Rider r;r.active=true;r.pack=0;r.transition=CarAnim::kTransitionMount;r.transitionProfile=0;
  r.transitionStage=CarAnim::kTransitionWait;TESIdleForm foreign;w.idle.idleForm=&foreign;w.data.queuedIdleAnim=&w.idle;
  CarAnim::UpdateTransition(r,&w.actor,&w.data,.01f);
  Check(!nativeCalls&&w.data.queuedIdleAnim==&w.idle&&r.transitionStage==CarAnim::kTransitionClear,"car preserves foreign queue before requesting body transition");
  w.data.queuedIdleAnim=nullptr;CarAnim::UpdateTransition(r,&w.actor,&w.data,.01f);
  Check(!nativeCalls&&r.transitionStage==CarAnim::kTransitionWait,"car leaves a cleanup tick after foreign idle");
  CarAnim::UpdateTransition(r,&w.actor,&w.data,.01f);
  Check(nativeCalls==1,"car body transition resumes after foreign idle cleanup");}
 {World w;CarAnim::Rider r;r.active=true;r.pack=0;r.transition=CarAnim::kTransitionMount;r.transitionProfile=0;
  AnimData arms;AnimIdle foreign;arms.idleAnim=&foreign;w.actor.animData1stPerson=&arms;
  w.idle.idleForm=&carForms[0];w.data.idleAnim=&w.idle;
  CarAnim::ClearTransitionSlot(r,&w.actor,&w.data);
  Check(nativeCalls&&arms.idleAnim==&foreign,"car body cleanup preserves first-person idle");}
 for(unsigned mode=0;mode<3;++mode){
  for(bool loop:{false,true}){
   {World w;CycleAnim::Rider r;r.active=true;r.current=&cycleForms[0];r.currentLoop=loop;r.oneshotCap=2.5f;
    r.machine.state=loop?CyclePolicy::kSIdle:CyclePolicy::kSKickL;
    CycleAnim::Signals sig;Invalid(r,w,[&]{CycleAnim::Update(r,&w.actor,sig,.01f);},"cycle retry",mode);}
   {World w;DeckAnim::Rider r;r.active=true;r.current=&deckForms[0];r.currentLoop=loop;r.oneshotCap=2.5f;
    DeckAnim::Signals sig;Invalid(r,w,[&]{DeckAnim::Update(r,&w.actor,sig,.01f);},"deck retry",mode);}
   {World w;CarAnim::Rider r;r.active=true;r.pack=0;r.current=&carForms[0];r.currentLoop=loop;r.oneshotCap=2.5f;
    CarAnim::Signals sig;Invalid(r,w,[&]{CarAnim::Update(r,&w.actor,sig,.01f);},"car retry",mode);}
  }
  {World w;CycleAnim::Rider r;r.active=true;r.current=&cycleForms[0];w.idle.idleForm=r.current;w.data.idleAnim=&w.idle;
   Invalid(r,w,[&]{CycleAnim::End(r,&w.actor);},"cycle end",mode);}
  {World w;DeckAnim::Rider r;r.active=true;r.current=&deckForms[0];w.idle.idleForm=r.current;w.data.idleAnim=&w.idle;
   Invalid(r,w,[&]{DeckAnim::End(r,&w.actor);},"deck end",mode);}
  for(bool suspend:{false,true}){World w;CarAnim::Rider r;r.active=true;r.pack=0;r.current=&carForms[0];w.idle.idleForm=r.current;w.data.idleAnim=&w.idle;
   Invalid(r,w,[&]{if(suspend)CarAnim::Suspend(r,&w.actor);else CarAnim::End(r,&w.actor);},"car stop/suspend",mode);}
  {World w;CycleAnim::Rider r;r.active=true;r.current=&cycleForms[0];r.machine.state=CyclePolicy::kSKickL;
   w.idle.idleForm=r.current;w.data.idleAnim=&w.idle;CycleAnim::Signals sig;sig.airborne=true;
   Invalid(r,w,[&]{CycleAnim::Update(r,&w.actor,sig,.01f);},"cycle kick stop",mode);}
  {World w;CarAnim::Rider r;r.active=true;r.pack=0;r.transition=CarAnim::kTransitionMount;r.transitionProfile=0;
   w.idle.idleForm=&carForms[0];w.data.idleAnim=&w.idle;
   Invalid(r,w,[&]{CarAnim::ClearTransitionSlot(r,&w.actor,&w.data);},"car transition clear",mode);}
  {World w;CarAnim::Rider r;r.active=true;r.pack=0;r.transition=CarAnim::kTransitionMount;r.transitionProfile=0;r.transitionStageTime=5;
   w.idle.idleForm=&transition;w.data.idleAnim=&w.idle;
   Invalid(r,w,[&]{CarAnim::FinishTransition(r,&w.data,true);},"car transition finish",mode);}
  {World w;CarAnim::Rider r;r.active=true;r.pack=0;r.current=&carForms[CarAnimPolicy::kGGear];r.machine.state=CarAnimPolicy::kSGear;r.seenActive=true;r.oneshotCap=5;
   w.idle.idleForm=r.current;w.data.idleAnim=&w.idle;CarAnim::Signals sig;sig.reverse=sig.reverseGear=true;
   Invalid(r,w,[&]{CarAnim::Update(r,&w.actor,sig,.01f);},"car interrupt",mode);}
  {World w;w.idle.idleForm=&carForms[0];w.data.idleAnim=&w.idle;w.data.animSequence[0]=&w.sequence;
   callback=[&]{if(mode==0)++Drivables::RideContinuation::generation;if(mode==1)w.actor.baseProcess=&w.replacement;if(mode==2)w.process.data=&w.other;invalidated=true;};
   IdleCleanup::StopForm(&w.data,&carForms[0]);Check(nativeCalls==1&&!staleCalls,"idle slot cleanup");}
 }
 for(unsigned mode=0;mode<3;++mode){
  World w;CycleAnim::Rider r;r.active=true;r.current=&cycleForms[0];r.serial=5;
  AnimIdle queued;queued.idleForm=r.current;w.data.queuedIdleAnim=&queued;w.data.idleAnim=&w.idle;w.idle.idleForm=r.current;
  NiControllerManager replacementManager;
  callback=[&]{invalidated=true;if(mode==0){r.active=true;++r.serial;r.current=&replacementIdle;}
   if(mode==1)w.data.nSceneRoot=&w.other;if(mode==2)w.data.controllerMngr=&replacementManager;};
  CycleAnim::End(r,&w.actor);
  Check(nativeCalls==1&&!staleCalls,"cycle cleanup stops after same-actor request/root/manager replacement");
  if(mode==0)Check(r.active&&r.current==&replacementIdle,"cycle cleanup preserves reentrant request");
 }
 std::printf("RiderRuntimeLifetime: %u checks, %u failures\n",checks,failures);return failures?1:0;
}
'''
cpp = WORK / 'runtime.cpp'
cpp.write_text(fixture)
for name, flags in ([] if a.native else [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]):
    exe = WORK / name
    subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)])
    assert result.returncode == (1 if a.baseline else 0)
if a.native:
    def win(path):
        return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
    for name, flags in [('optimized', ['/O2', '/fp:precise']), ('checked', ['/Od', '/RTC1'])]:
        exe = WORK / (name + '.exe')
        bat = WORK / (name + '.bat')
        command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags, '/I' + win(ROOT), win(cpp), '/Fe:' + win(exe)])
        bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
        subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', win(bat)], cwd=WORK, check=True)
        result = subprocess.run([str(exe)])
        assert result.returncode == (1 if a.baseline else 0)
