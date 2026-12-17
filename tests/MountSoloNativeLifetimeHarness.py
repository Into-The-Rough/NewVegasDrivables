"""Actual solo/swim owners and continuation guards at the verified native stop boundary."""
from pathlib import Path
import argparse
import difflib
import os
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BASELINE = '9ea1cf94'
parser = argparse.ArgumentParser()
parser.add_argument('--native', action='store_true')
parser.add_argument('--source-root', type=Path, default=ROOT)
args = parser.parse_args()
work = ROOT / 'build/core_to_5000/solo_swim_audit/replay'
work.mkdir(parents=True, exist_ok=True)


def read(name, old=False):
    if old:
        return subprocess.check_output(['git', 'show', BASELINE + ':' + name], cwd=ROOT, text=True)
    return (args.source_root / name).read_text()


def function(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 0
    for token in re.finditer(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]', source[brace:], re.S):
        if token.group() == '{':
            depth += 1
        elif token.group() == '}':
            depth -= 1
            if not depth:
                return source[start:brace + token.end()]
    raise AssertionError(signature)


def no_includes(source):
    return '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))


prefix = r'''
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#ifdef _MSC_VER
using UInt32=unsigned long;
#define EDX ,void*
#else
using UInt32=std::uint32_t;
#define __thiscall
#define __fastcall
#define __forceinline inline
#define EDX
#endif
using UInt8=unsigned char;
using UInt16=unsigned short;
struct NiVector3{float x=0,y=0,z=0;};
struct AnimData;
class Actor;
class TESObjectREFR;
bool IsActorBoundary(const TESObjectREFR*);
uintptr_t NativeAddress(uintptr_t address);
template<class R=void,class... A> R ThisCall(uintptr_t address,void* self,A... args){
 return ((R(__thiscall*)(void*,A...))NativeAddress(address))(self,args...);
}
#ifdef _MSC_VER
#pragma pack(push,4)
#endif
struct NiControllerSequence{
 enum{ kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut,kState_TransSource,kState_TransDest };
 char prefix[0x2c]={};float beginKeyTime=0,endKeyTime=1,lastTime=0,weightedLastTime=0,lastScaledTime=0;
 char manager[4]={};UInt32 state=kState_Animating;
};
struct BSAnimGroupSequence:NiControllerSequence{};
class TESForm{public:char prefix[0xc]={};UInt32 refID=0;};
class TESObjectREFR:public TESForm{public:
 char beforeBase[0x20-sizeof(TESForm)]={};TESForm*baseForm=nullptr;NiVector3 rotation,position;
 char tail[0x68-0x3c]={};bool IsActor()const{return IsActorBoundary(this);}
};
class BaseProcess{public:
PROCESS_SLOTS
 virtual AnimData* GetAnimData(){return animation;}
 char beforeData[0x1c0-sizeof(void*)]={};AnimData*animation=nullptr;
};
class Actor:public TESObjectREFR{public:BaseProcess*baseProcess=nullptr;
 char beforeSwimming[0x14d-0x68-sizeof(void*)]={};UInt8 isSwimming=0;char tail[0x1b4-0x14e]={};
};
class PlayerCharacter:public Actor{public:char beforeFirst[0x690-sizeof(Actor)]={};AnimData*animData1stPerson=nullptr;static PlayerCharacter*GetSingleton();};
class TESIdleForm:public TESForm{public:char beforeData[0x38-sizeof(TESForm)]={};struct{UInt8 groupFlags=0;UInt8 rest[7]={};}data;};
class AnimIdle{public:char prefix[8]={};UInt32 unk08=1,kind=3,unk10=0;UInt32 sequenceID=0;BSAnimGroupSequence*agSequence=nullptr;
 char beforeForm[0x2c-0x18-sizeof(void*)]={};TESIdleForm*idleForm=nullptr;
};
struct AnimData{
 enum{kSequence_Movement=1};UInt32 unknown=0;Actor*actor=nullptr;void*nSceneRoot=nullptr;
 char beforeTeardown[0xcd-4-2*sizeof(void*)]={};UInt8 byte0CD=0;char beforeManager[0xd8-0xce]={};void*controllerMngr=this;BSAnimGroupSequence*animSequence[8]={};
 char beforeIdle[0x124-0xe0-8*sizeof(void*)]={};AnimIdle*idleAnim=nullptr;AnimIdle*queuedIdleAnim=nullptr;
SDK_PLAY
SDK_STOP
SDK_BLEND
};
#ifdef _MSC_VER
#pragma pack(pop)
#endif
static_assert(offsetof(NiControllerSequence,state)==0x44);
static_assert(offsetof(NiControllerSequence,lastScaledTime)==0x3c);
static_assert(offsetof(TESIdleForm,data)==0x38);
#ifdef _MSC_VER
static_assert(offsetof(AnimIdle,agSequence)==0x18);
static_assert(offsetof(AnimIdle,idleForm)==0x2c);
static_assert(sizeof(UInt32)==4);
static_assert(sizeof(TESObjectREFR)==0x68);
static_assert(offsetof(TESObjectREFR,baseForm)==0x20);
static_assert(offsetof(Actor,baseProcess)==0x68);
static_assert(offsetof(Actor,isSwimming)==0x14d);
static_assert(offsetof(PlayerCharacter,animData1stPerson)==0x690);
static_assert(offsetof(BaseProcess,animation)==0x1c0);
static_assert(offsetof(AnimData,actor)==0x04);
static_assert(offsetof(AnimData,nSceneRoot)==0x08);
static_assert(offsetof(AnimData,animSequence)==0xe0);
static_assert(offsetof(AnimData,idleAnim)==0x124);
static_assert(offsetof(AnimData,queuedIdleAnim)==0x128);
#endif
struct Sound{UInt32 soundKey=0xFFFFFFFF;};
#include "audio/SoundPlayback.h"
#include "drivables/MountSolo.h"
#include "drivables/MountSwimming.h"
#include "drivables/MountSwimPolicy.h"
#include "drivables/RideContinuation.h"
#include "drivables/RideControlsPolicy.h"
#ifdef _MSC_VER
#include "drivables/Config.h"
#else
namespace Drivables{
 struct Config{
  float mountRunThreshold=0;
  bool mountTransitions=true,livingMount=true,horseAppearance=true,mountHornStrikeFront=true;
  UInt32 keyHorn=0,keyForward=1,keyRight=2,keyLeft=3;
  char mountHornClip[128]={},mountHornRunClip[128]={};
  float mountHornStrikeAt=0,mountHornRunStrikeAt=0,mountHornRunSeconds=0;
 };
}
#endif
namespace Drivables::HorseAppearance { bool IsBase(UInt32 id){return id==900;} }
PROFILE_ABILITY
std::vector<std::string> events;
constexpr bool sharedCleanup=SHARED_CLEANUP;
void Event(const char*name){events.push_back(name);}
void Log(const char*,...){Event("log");}
TESForm horseBase;
Actor mount,replacementMount;PlayerCharacter rider,replacementRider;
BaseProcess mountProcess,riderProcess,replacementProcess;
AnimData mountData,riderData,replacementData,firstData;
PlayerCharacter*player=&rider;
std::map<UInt32,TESForm*> forms;
bool IsActorBoundary(const TESObjectREFR*f){return f==&mount||f==&replacementMount||f==&rider||f==&replacementRider;}
PlayerCharacter*PlayerCharacter::GetSingleton(){return player;}
TESForm*LookupForm(UInt32 id){auto i=forms.find(id);return i==forms.end()?nullptr:i->second;}
namespace Drivables{
namespace Hints { inline void Used(const char*) {} }
 struct Bank{UInt32 vehRefID=0;bool driving=true,driveActive=true;MountSolo::State solo;MountSwimming::State swim;};
 Bank banks[2];Bank*s_cur=&banks[0];unsigned s_cycleAPGeneration=0;
 #define s_vehRefID (s_cur->vehRefID)
 #define s_driving (s_cur->driving)
 #define s_driveActive (s_cur->driveActive)
 TESObjectREFR*ResolveVehicleRef(UInt32 id){return (TESObjectREFR*)LookupForm(id);}
 bool keys[4]={};bool water=false;unsigned hits=0,resets=0;
 bool KeyHeld(UInt32 key){assert(key<4);return keys[key];}
 namespace RideControls{bool Held(Action action){switch(action){
  case Action::Horn:return KeyHeld(0);case Action::MoveForward:return KeyHeld(1);
  case Action::MoveRight:return KeyHeld(2);case Action::MoveLeft:return KeyHeld(3);
  default:assert(false);return false;}}}
 void ResetMountKickContext(){++resets;Event("reset kick");}
 void DeliverMountKick(Actor*m,PlayerCharacter*p,bool){assert(m==&mount&&p==&rider);++hits;Event("kick");}
 bool ActorInWater(Actor*m){assert(m==&mount);return water;}
 const char*LivingMountSlotText(Actor*){Event("slot text");return "slot";}
 void*GetVehicleAnimData(Actor*m){return m->baseProcess?m->baseProcess->GetAnimData():nullptr;}
 void PlayRandomFromFolder(const char*,float v,const NiVector3*p){assert((v==1||v==.5f||v==.35f)&&!p);Event("splash");}
 namespace SoundPlayback{
  void StartLoopFile(const Source&,Sound* handle,const char*,float){Event("loop start");handle->soundKey=1;}
  void SetLoopVolDb(const Source&,Sound&,float){Event("loop volume");}
  void StopLoopHandle(bool,Sound& handle){Event("loop stop");handle=Sound();}
 }
 UInt32 sourceID=0;bool sourceFlag=false;float sourceGain=1;Sound swimLoop;
 const SoundPlayback::Source swimSource{sourceID,sourceFlag,sourceFlag,sourceFlag,sourceGain,sourceGain,true};
TOKEN_FUNCTIONS
}
IDLE_CLEANUP
namespace IdleQueue {bool Live(AnimData*d,Actor*a){return d&&a&&d->actor==a&&!d->byte0CD&&d->nSceneRoot&&d->controllerMngr;}bool Available(AnimData*d,Actor*a){return Live(d,a)&&!d->queuedIdleAnim;}}
namespace HorseMount{
 static TESIdleForm*s_soloForms[kSoloClipCount]={};
 static bool s_soloBuildAttempted=true,s_soloBuildOk=true;
 static bool BuildSoloForms(){Event("build boundary");s_soloBuildAttempted=true;return s_soloBuildOk;}
 namespace HorseAction{struct State{unsigned id=0xff;};bool Active(const State&s){return s.id!=0xff;}}
 enum{kPivotLeft=1,kPivotRight=2};
 struct Rider{HorseAction::State action;bool actionStopping=false,jumpLaunchDue=false;const char*actionStopReason=nullptr;float actionStopElapsed=0,actionStopRetry=0;unsigned actionClearFrames=0;}s_player;
PURE_PIVOT
HORSE_FUNCTIONS
 float ActionSweepRate(){return 3.5f;}
 float SoloClipSeconds(unsigned clip PROFILE_PARAM){assert(clip<kSoloClipCount);return 1.0f+float(clip%3)*0.25f;}
 float SoloClipSweepDegrees(unsigned clip){return clip==kSoloWalkLeft180?-180.0f:clip==kSoloWalkRight180?180.0f:0;}
 const char*SoloClipName(unsigned){return "clip";}
 const char*LastActionName(){return "pair";}
 void HoldSoloClipRate(TESObjectREFR*m,unsigned clip,float){assert(m==&mount&&clip<kSoloClipCount);Event("rate");}
}
TESIdleForm idleForms[HorseMount::kSoloClipCount],foreignForm;
AnimIdle activeIdle,queuedIdle;
BSAnimGroupSequence sequence;
unsigned callbackCount=0,stopCount=0,playCount=0,queueReleaseCount=0;
unsigned mutation=0;bool interceptVeto=false,callbackSentinel=false,freedData=false;
Drivables::MountSolo::State soloSentinel;
Drivables::MountSwimming::State swimSentinel;
AnimData*allocatedData=nullptr;
void Mutate(){
 using namespace Drivables;
 ++callbackCount;Event(interceptVeto?"stop event veto":"stop event allow");
 if(!mutation)return;
 if(callbackSentinel){
  auto&s=banks[0].solo;s.livingMountSolo=HorseMount::kSoloAttackFrontLegs;s.livingMountSoloTimer=7.75f;
  s.livingMountSoloRate=87;s.livingMountSoloCooldown=32;s.livingMountSinceOverlay=77;s.livingMountSoloStruck=false;
  auto&w=banks[0].swim;w.livingMountSwimClip=HorseMount::kSoloSwimEnter;w.livingMountSwimEnter=91;
  w.livingMountSplashPending=81;w.livingMountSwimSwitch=71;soloSentinel=s;swimSentinel=w;
 }
 switch(mutation){
 case 1:s_cur=&banks[1];break;
 case 2:++s_cycleAPGeneration;break;
 case 3:s_driving=false;break;
 case 4:s_driveActive=false;break;
 case 5:s_vehRefID=999;break;
 case 6:forms[mount.refID]=&replacementMount;break;
 case 7:forms.erase(mount.refID);break;
 case 8:mount.baseProcess=&replacementProcess;break;
 case 9:mount.baseProcess=nullptr;break;
 case 10:mountProcess.animation=&replacementData;break;
 case 11:mountProcess.animation=nullptr;break;
 case 12:forms[rider.refID]=&replacementRider;break;
 case 13:forms.erase(rider.refID);break;
 case 14:rider.baseProcess=&replacementProcess;break;
 case 15:rider.baseProcess=nullptr;break;
 case 16:riderProcess.animation=&replacementData;break;
 case 17:riderProcess.animation=nullptr;break;
 case 18:++s_cycleAPGeneration;s_cur=&banks[0];s_driving=s_driveActive=true;s_vehRefID=mount.refID;break;
 case 19:mountProcess.animation=&replacementData;delete allocatedData;allocatedData=nullptr;freedData=true;break;
 default:std::abort();
 }
}
int __fastcall NativeRelease(AnimData*data EDX,AnimIdle**slot){
 assert(slot==&data->queuedIdleAnim);assert(*slot&&(*slot)->idleForm!=&foreignForm);
 ++queueReleaseCount;Event("release owned queue");*slot=nullptr;return 0;
}
void __fastcall NativeStop(AnimData*data EDX,bool dropQueue,bool force){
 ++stopCount;Event(dropQueue?"stop drop queue":"stop retain queue");assert(!force);
 AnimIdle*active=data->idleAnim;
 if(active&&active->agSequence&&data->animSequence[active->sequenceID]==active->agSequence){
  UInt32 state=active->agSequence->state;
  if(state==NiControllerSequence::kState_EaseIn||state==NiControllerSequence::kState_TransDest){Event("ease-in refusal");return;}
  //498a4c reaches knvse's 4994f6 interception even for section zero.
  Mutate();
  //the freed-data case isolates the plugin's borrow after native return.
  if(freedData)return;
  if(!interceptVeto)data->animSequence[active->sequenceID]=nullptr;
 }
 data->idleAnim=nullptr;
 if(dropQueue)data->queuedIdleAnim=nullptr;
 else{data->idleAnim=data->queuedIdleAnim;data->queuedIdleAnim=nullptr;}
}
void __fastcall NativeBlend(AnimData*data EDX,UInt32 slot,int flag){
 assert(slot<8&&!flag);Mutate();
 if(freedData)return;
 if(!interceptVeto){
  if(data->animSequence[slot])data->animSequence[slot]->state=NiControllerSequence::kState_EaseOut;
  data->animSequence[slot]=nullptr;
 }
}
void __fastcall NativePlay(AnimData*data EDX,TESIdleForm*idle,Actor*actor,int section,int playType){
 assert(data->actor==actor&&section==(idle->data.groupFlags&0x3f)&&playType==3);
 ++playCount;Event("queue play");queuedIdle={};queuedIdle.idleForm=idle;queuedIdle.sequenceID=section;data->queuedIdleAnim=&queuedIdle;
 //497f20 queues through 445200; ready stays zero until later main-thread postprocess.
}
uintptr_t NativeAddress(uintptr_t address){
 switch(address){case 0x498670:return (uintptr_t)&NativeRelease;case 0x498910:return (uintptr_t)&NativeStop;case 0x497F20:return (uintptr_t)&NativePlay;case 0x4994F0:return (uintptr_t)&NativeBlend;default:std::abort();}
}
SOLO_OWNER
SWIMMING_OWNER
'''

tests = r'''
using namespace Drivables;
void Reset(){
 if(allocatedData){delete allocatedData;allocatedData=nullptr;}
 banks[0]={};banks[1]={};s_cur=&banks[0];s_cycleAPGeneration=10;
 mount={};rider={};replacementMount={};replacementRider={};mountData={};riderData={};replacementData={};firstData={};
 horseBase.refID=900;mount.baseForm=&horseBase;
 mount.refID=200;rider.refID=20;replacementMount.refID=200;replacementRider.refID=20;
 mount.baseProcess=&mountProcess;rider.baseProcess=&riderProcess;replacementMount.baseProcess=&replacementProcess;replacementRider.baseProcess=&replacementProcess;
 mountProcess.animation=&mountData;riderProcess.animation=&riderData;replacementProcess.animation=&replacementData;
 mountData.actor=&mount;riderData.actor=&rider;replacementData.actor=&replacementMount;
 mountData.nSceneRoot=riderData.nSceneRoot=(void*)1;rider.animData1stPerson=&firstData;player=&rider;
 banks[0].vehRefID=banks[1].vehRefID=mount.refID;forms.clear();forms[mount.refID]=&mount;forms[rider.refID]=&rider;
 for(unsigned i=0;i<HorseMount::kSoloClipCount;++i){idleForms[i]={};idleForms[i].refID=1000+i;HorseMount::s_soloForms[i]=&idleForms[i];}
 foreignForm={};foreignForm.refID=4000;HorseMount::s_soloBuildAttempted=HorseMount::s_soloBuildOk=true;HorseMount::s_player={};
 sequence={};activeIdle={};queuedIdle={};activeIdle.idleForm=&idleForms[HorseMount::kSoloWalkStart];activeIdle.agSequence=&sequence;
 mountData.idleAnim=&activeIdle;mountData.animSequence[0]=&sequence;
 mutation=callbackCount=stopCount=playCount=queueReleaseCount=hits=resets=0;interceptVeto=callbackSentinel=freedData=false;
 for(bool&key:keys)key=false;water=false;events.clear();
}
void Dump(const char*name){
 auto&s=banks[0].solo;auto&w=banks[0].swim;
 printf("%s %u %.3f %.3f %.3f %u %u %.3f %.3f %.3f %u %u %u %u\n",name,unsigned(s.livingMountSolo),s.livingMountSoloTimer,s.livingMountSoloCooldown,s.livingMountSoloRate,unsigned(s.livingMountSoloStruck),unsigned(w.livingMountSwimClip),w.livingMountSwimSwitch,w.livingMountSwimEnter,w.livingMountSplashPending,stopCount,playCount,queueReleaseCount,callbackCount);
 for(auto&e:events)printf("  %s\n",e.c_str());
}
bool SentinelSame(){
 const auto&s=banks[0].solo;const auto&w=banks[0].swim;
 return s.livingMountSolo==soloSentinel.livingMountSolo&&s.livingMountSoloTimer==soloSentinel.livingMountSoloTimer
  &&s.livingMountSoloRate==soloSentinel.livingMountSoloRate&&s.livingMountSoloCooldown==soloSentinel.livingMountSoloCooldown
  &&s.livingMountSinceOverlay==soloSentinel.livingMountSinceOverlay&&s.livingMountSoloStruck==soloSentinel.livingMountSoloStruck
  &&w.livingMountSwimClip==swimSentinel.livingMountSwimClip&&w.livingMountSwimEnter==swimSentinel.livingMountSwimEnter
  &&w.livingMountSplashPending==swimSentinel.livingMountSplashPending&&w.livingMountSwimSwitch==swimSentinel.livingMountSwimSwitch;
}
void SoloTick(){
 Config cfg;cfg.livingMount=cfg.horseAppearance=true;cfg.mountRunThreshold=140;BASELINE_KEYS
 LivingMount::State motion;LivingMount::Input command;
 MountSolo::Input in{0,255,0,false,false,true,true,false,false,false,false,0};
 MountSolo::Update(banks[0].solo,&mount,&rider,cfg,motion,command,in,.05f);
}
void SeedSolo(){auto&s=banks[0].solo;s.livingMountSolo=HorseMount::kSoloWalkStart;s.livingMountSoloLength=1;s.livingMountSoloTimer=.5f;}
void SwimTick(unsigned branch){
 water=branch!=2;
 if(branch==0){banks[0].solo.livingMountSolo=HorseMount::kSoloWalkStart;banks[0].swim.livingMountSwimSwitch=.8f;}
 else if(branch==1){banks[0].swim.livingMountSwimming=true;banks[0].swim.livingMountSwimClip=HorseMount::kSoloSwimIdle;banks[0].swim.livingMountSwimSwitch=0;}
 else{banks[0].swim.livingMountSwimming=true;banks[0].swim.livingMountSwimClip=HorseMount::kSoloSwimIdle;}
 SWIM_OBSERVE
 bool airborne=false;MountSwimming::Update(banks[0].swim,&mount,banks[0].solo.livingMountSolo,airborne,LivingMount::kIdleGroup,30,0,.05f SWIM_ARGUMENTS);
}
void Valid(){
 for(unsigned mode=0;mode<6;++mode){Reset();
  if(mode==1){queuedIdle.idleForm=&foreignForm;mountData.queuedIdleAnim=&queuedIdle;}
  if(mode==2){queuedIdle.idleForm=&idleForms[1];mountData.queuedIdleAnim=&queuedIdle;}
  if(mode==3)sequence.state=NiControllerSequence::kState_EaseIn;
  if(mode==4)sequence.state=NiControllerSequence::kState_TransDest;
  if(mode==5)interceptVeto=true;
  bool stopped=HorseMount::StopSoloClip(&mount);assert(stopped==(sharedCleanup||(mode!=3&&mode!=4)));
  assert(callbackCount==(sharedCleanup?(mode==5?2u:1u):(mode==3||mode==4?0u:1u)));
  assert(mode!=1||mountData.idleAnim==&queuedIdle);assert(mode!=2||queueReleaseCount==1);
  if(mode!=1)assert(mountData.idleAnim==(stopped?nullptr:&activeIdle));
  Dump("valid helper");
 }
 Reset();assert(HorseMount::StopSoloClip(nullptr));TESObjectREFR nonactor;assert(HorseMount::StopSoloClip(&nonactor));
 mount.baseProcess=nullptr;assert(HorseMount::StopSoloClip(&mount));Dump("missing animation");
 for(unsigned clip=0;clip<HorseMount::kSoloClipCount;++clip){Reset();mountData.idleAnim=nullptr;mountData.animSequence[0]=nullptr;
  PROFILE_CLIP
  assert(HorseMount::PlaySoloClip(&mount,clip));assert(playCount==1&&callbackCount==0&&mountData.queuedIdleAnim->idleForm==&idleForms[clip]);
  assert(!HorseMount::PlaySoloClip(&mount,clip));Dump("async solo play");
 }
 Reset();assert(!HorseMount::PlaySoloClip(nullptr,0));assert(!HorseMount::PlaySoloClip(&mount,HorseMount::kSoloClipCount));
 mountData.idleAnim=nullptr;mountData.nSceneRoot=nullptr;assert(!HorseMount::PlaySoloClip(&mount,0));mountData.nSceneRoot=(void*)1;
 HorseMount::s_soloBuildOk=false;assert(!HorseMount::PlaySoloClip(&mount,0));HorseMount::s_soloBuildAttempted=false;assert(!HorseMount::PlaySoloClip(&mount,0));Dump("play refusal");
 for(unsigned mode=0;mode<3;++mode){Reset();SeedSolo();if(mode==1)sequence.state=NiControllerSequence::kState_EaseIn;if(mode==2)interceptVeto=true;SoloTick();
  assert(banks[0].solo.livingMountSolo==((sharedCleanup||mode!=1)?0xff:HorseMount::kSoloWalkStart));
  assert(banks[0].solo.livingMountSoloTimer==0&&banks[0].solo.livingMountSoloRate==0);
  assert(banks[0].solo.livingMountSoloCooldown==((sharedCleanup||mode!=1)?1.0f:0.0f));Dump("valid solo stop");}
 for(unsigned branch=0;branch<3;++branch)for(unsigned mode=0;mode<3;++mode){Reset();if(mode==1)sequence.state=NiControllerSequence::kState_EaseIn;if(mode==2)interceptVeto=true;SwimTick(branch);
  auto&w=banks[0].swim;assert(w.livingMountSwimming==(branch!=2));
  if(branch==0)assert(banks[0].solo.livingMountSolo==0xff&&w.livingMountSwimClip==0xff&&playCount==0);
  if(branch==1){bool requested=sharedCleanup||mode!=1;assert(playCount==(requested?1u:0u));
   assert(w.livingMountSwimClip==(requested?HorseMount::kSoloSwimForward:HorseMount::kSoloSwimIdle));
   assert(w.livingMountSwimSwitch==(requested?.4f:.25f));}
  if(branch==2)assert(w.livingMountSwimClip==0xff&&w.livingMountSwimEnter==0&&w.livingMountSplashPending==0&&playCount==0);
  Dump("valid swim stop");}
 Reset();assert(!HorseMount::ReleasePivot());HorseMount::s_player.action.id=HorseMount::kPivotLeft;assert(HorseMount::ReleasePivot());
 auto&r=HorseMount::s_player;assert(r.actionStopping&&r.actionStopRetry==.05f&&!strcmp(r.actionStopReason,"kick"));
 r.actionStopElapsed=2;assert(HorseMount::ReleasePivot()&&r.actionStopElapsed==2);assert(!callbackCount);Dump("pure pivot");
 puts("valid controls pass");
}
void Tokens(){
 for(unsigned m=1;m<=18;++m){Reset();auto a=RideContinuation::Capture(&mount);auto b=RideContinuation::Capture(&rider);mutation=m;Mutate();
  bool riderOnly=m>=12&&m<=17;assert(RideContinuation::Current(a)==riderOnly);assert(!RideContinuation::Current(b)||(m>=8&&m<=11));
 }
 Reset();auto noActor=RideContinuation::Capture();assert(RideContinuation::Current(noActor));
 auto fp=RideContinuation::Capture(&rider,&firstData,true);assert(RideContinuation::Current(fp));rider.animData1stPerson=&replacementData;assert(!RideContinuation::Current(fp));
 Reset();mountProcess.animation=nullptr;auto empty=RideContinuation::Capture(&mount);mountProcess.animation=&replacementData;assert(RideContinuation::Current(empty));
 puts("actual token invalidations pass");
}
int Regressions(){
 unsigned failures=0,cases=0;
 for(unsigned m=1;m<=18;++m)for(unsigned queue=0;queue<2;++queue)for(unsigned veto=0;veto<2;++veto){
  bool riderOnly=m>=12&&m<=17;
  if(!riderOnly){Reset();mutation=m;interceptVeto=veto!=0;if(queue){queuedIdle.idleForm=&foreignForm;mountData.queuedIdleAnim=&queuedIdle;}
   bool stopped=HorseMount::StopSoloClip(&mount);++cases;assert(callbackCount==1);if(stopped)++failures;
  }
  Reset();SeedSolo();mutation=m;callbackSentinel=true;interceptVeto=veto!=0;
  if(queue){queuedIdle.idleForm=&foreignForm;mountData.queuedIdleAnim=&queuedIdle;}
  SoloTick();++cases;assert(callbackCount==(sharedCleanup&&riderOnly&&veto?2u:1u));if(!SentinelSame())++failures;
  if(!riderOnly)for(unsigned branch=0;branch<3;++branch){Reset();mutation=m;callbackSentinel=true;interceptVeto=veto!=0;
   if(queue){queuedIdle.idleForm=&foreignForm;mountData.queuedIdleAnim=&queuedIdle;}
   SwimTick(branch);++cases;assert(callbackCount==1);if(!SentinelSame())++failures;
  }
 }
 printf("stop callback regressions: %u cases, %u failures\n",cases,failures);
 return failures?2:0;
}
int Freed(){
 Reset();allocatedData=new AnimData(mountData);mountProcess.animation=allocatedData;mutation=19;
 bool stopped=HorseMount::StopSoloClip(&mount);assert(callbackCount==1&&freedData&&!stopped);puts("freed animation borrow aborted");return 0;
}
int main(int argc,char**argv){
 if(argc>1&&!strcmp(argv[1],"regressions"))return Regressions();
 if(argc>1&&!strcmp(argv[1],"freed"))return Freed();
 if(argc>1&&!strcmp(argv[1],"tokens")){Tokens();return 0;}
 Valid();return 0;
}
'''


def translation(old):
    horse = read('drivables/HorseMount.cpp', old)
    core = read('Drivables.cpp', old)
    sdk = read('nvse/GameProcess.h', old)
    bodies = '\n'.join(function(horse, signature) for signature in [
        'static AnimData* HorseAnimData(', 'static bool SequenceActive(',
        'bool SoloClipActive(', 'bool StopSoloClip(', 'bool PlaySoloClip('])
    if not old:
        horns = horse[horse.index('struct HornForm {'):horse.index('static TESIdleForm* s_deathRiderForms')]
        slots = horse[horse.index('constexpr UInt32 kSoloFormSlots'):horse.index('bool SoloClipActive(')]
        bodies = horns + slots + function(horse, 'static bool IsSolo(') + '\n' + function(horse, 'static bool IsHornSlot(') + r"""
        static TESIdleForm* HornFormFor(const char* path) {
            for (auto& entry : s_hornForms)
                if (entry.form && !strcmp(entry.path, path)) return entry.form;
            return nullptr;
        }
        """ + bodies
    token = '\n'.join(function(core, signature) for signature in [
        'RideContinuation::Token RideContinuation::Capture(', 'bool RideContinuation::Current('])
    pivot = '\n'.join(function(horse, signature) for signature in [
        'static void BeginActionStop(', 'bool PivotActive(', 'bool ReleasePivot('])
    out = prefix.replace('PROCESS_SLOTS', '\n'.join(f'virtual void Padding{i}(){{}}' for i in range(0x1b8 // 4)))
    if old:
        #compile the replay with its original input bindings and solo API
        config = read('drivables/Config.h', True).replace('../dynamics/', 'dynamics/')
        out = out.replace('#include "drivables/Config.h"', config.replace('#pragma once', ''))
        header = read('drivables/MountSolo.h', True).replace('#include "HorseMount.h"', read('drivables/HorseMount.h', True))
        header = header.replace('#include "LivingMount.h"', '#include "drivables/LivingMount.h"')
        out = out.replace('#include "drivables/MountSolo.h"', header.replace('#pragma once', ''))
        out = out.replace('PROFILE_PARAM', '').replace('PROFILE_ABILITY', '')
    else:
        ability = read('drivables/MountAbility.h')
        checks = [function(ability, 'inline bool ' + name + '(') for name in ('HorseBody', 'Kick', 'HornClip', 'HornRunClip', 'Horn')]
        out = out.replace('PROFILE_PARAM', ', const Drivables::Config*')
        out = out.replace('PROFILE_ABILITY', 'namespace Drivables::MountAbility {\n' + '\n'.join(checks) + '\n}')
    for key, value in [('SDK_PLAY', function(sdk, '__forceinline void PlayIdle(')),
                       ('SDK_STOP', function(sdk, '__forceinline void StopIdle(')),
                       ('SDK_BLEND', function(sdk, 'void BlendSequence(')),
                       ('SHARED_CLEANUP', 'false' if old else 'true'),
                       ('IDLE_CLEANUP', '' if old else 'namespace IdleCleanup' + read('drivables/IdleCleanup.h').split('namespace IdleCleanup', 1)[1]),
                       ('TOKEN_FUNCTIONS', token), ('HORSE_FUNCTIONS', bodies), ('PURE_PIVOT', pivot),
                       ('SOLO_OWNER', no_includes(read('drivables/MountSolo.cpp', old))),
                       ('SWIMMING_OWNER', no_includes(read('drivables/MountSwimming.cpp', old)))]:
        out = out.replace(key, value)
    adapted_tests = tests.replace('SWIM_OBSERVE', '' if old else 'MountSwimming::Observe(banks[0].swim,&mount);')
    adapted_tests = adapted_tests.replace('SWIM_ARGUMENTS', '' if old else ',120,false,swimSource,swimLoop,0,0')
    keys = 'cfg.keyHorn=0;cfg.keyForward=1;cfg.keyRight=2;cfg.keyLeft=3;'
    adapted_tests = adapted_tests.replace('BASELINE_KEYS', keys if old else '')
    profile = r"""
  if(HorseMount::IsHornSlot(clip)){
   Config config;
   bool running=clip==HorseMount::kSoloMountHornRun;
   auto& horn=HorseMount::s_hornForms[running?1:0];
   snprintf(horn.path,sizeof(horn.path),"%s",running?"run.kf":"idle.kf");
   snprintf(running?config.mountHornRunClip:config.mountHornClip,sizeof(config.mountHornClip),"%s",running?"run.kf":"idle.kf");
   horn.form=&idleForms[clip];
   HorseMount::s_soloForms[clip]=nullptr;
   assert(!HorseMount::PlaySoloClip(&mount,clip));
   assert(HorseMount::PlaySoloClip(&mount,clip,&config));
   assert(playCount==1&&callbackCount==0&&mountData.queuedIdleAnim->idleForm==horn.form);
   assert(!HorseMount::PlaySoloClip(&mount,clip,&config));
   continue;
  }
"""
    return out + adapted_tests.replace('PROFILE_CLIP', '' if old else profile)


def windows(path):
    return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()


def run(exe, label, mode, case=''):
    result = subprocess.run([str(exe)] + ([case] if case else []), capture_output=True, text=True,
                            env=dict(os.environ, ASAN_OPTIONS='detect_leaks=1'))
    (work / f'{label}-{mode}-{case or "valid"}.log').write_text(result.stdout + result.stderr)
    return result


modes = [('win32', ['/O2', '/fp:precise']), ('win32_rtc', ['/Od', '/RTC1'])] if args.native else [
    ('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]
for mode, flags in modes:
    outputs = {}
    for label, old in [('baseline', True), ('candidate', False)]:
        cpp = work / (label + '.cpp')
        cpp.write_text(translation(old))
        exe = work / (label + '-' + mode + ('.exe' if args.native else ''))
        if args.native:
            command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags,
                                               '/I' + windows(args.source_root), windows(cpp), '/Fe:' + windows(exe)])
            bat = work / (label + '.bat')
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
            subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=work, check=True)
        else:
            subprocess.run(['g++', '-std=c++17', '-Wno-invalid-offsetof',
                            *flags, '-I', str(args.source_root), str(cpp), '-o', str(exe)], check=True)
        valid = run(exe, label, mode)
        assert valid.returncode == 0 and not valid.stderr, valid.stdout + valid.stderr
        outputs[label] = valid.stdout
        tokens = run(exe, label, mode, 'tokens')
        assert tokens.returncode == 0 and not tokens.stderr, tokens.stdout + tokens.stderr
        regressions = run(exe, label, mode, 'regressions')
        assert regressions.returncode == (2 if old else 0), regressions.stdout + regressions.stderr
        assert not regressions.stderr, regressions.stderr
        print(label, mode, regressions.stdout.strip(), flush=True)
        if mode == 'sanitized':
            freed = run(exe, label, mode, 'freed')
            if old:
                assert freed.returncode != 0 and 'heap-use-after-free' in freed.stderr, freed.stdout + freed.stderr
            else:
                assert freed.returncode == 0 and not freed.stderr, freed.stdout + freed.stderr
            print(label, mode, 'freed-animation expected failure' if old else 'freed-animation guarded', flush=True)
    def unaffected_controls(output):
        records = re.split(r'(?m)(?=^[^ \n])', output)
        changed = ('valid helper ', 'valid solo stop ', 'valid swim stop ')
        return ''.join(record for record in records if not record.startswith(changed))
    before, after = map(unaffected_controls, (outputs['baseline'], outputs['candidate']))
    if before != after:
        print(''.join(difflib.unified_diff(before.splitlines(True), after.splitlines(True)))[:10000])
        raise SystemExit('unaffected valid behavior changed: ' + mode)
    print(mode, 'unaffected valid controls identical:', len(after.splitlines()), 'records; shared cleanup contracts checked', flush=True)
