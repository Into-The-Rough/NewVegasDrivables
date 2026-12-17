"""Actual paired stop and teardown bodies at verified native StopIdle callbacks."""
from pathlib import Path
import argparse
import difflib
import re
import subprocess

ROOT=Path(__file__).resolve().parents[1]
BASELINE='12def5d6'
p=argparse.ArgumentParser();p.add_argument('--source-root',type=Path,default=ROOT);p.add_argument('--native',action='store_true');a=p.parse_args()
WORK=ROOT/'build/core_to_10000/horse_end/replay'/('native' if a.native else 'host');WORK.mkdir(parents=True,exist_ok=True)

def read(name,old=False):
    return subprocess.check_output(['git','show',BASELINE+':'+name],cwd=ROOT,text=True) if old else (a.source_root/name).read_text()

def block(s,m):
    start=s.index(m);opening=s.index('{',start);depth=0
    for item in re.finditer(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]',s[opening:],re.S):
        if item.group()=='{':depth+=1
        elif item.group()=='}':
            depth-=1
            if not depth:return s[start:opening+item.end()]
    raise AssertionError(m)

PREFIX=r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#ifdef _MSC_VER
using UInt32=unsigned long;using LONG=long;
#define EDX ,void*
#else
using UInt32=std::uint32_t;using LONG=std::int32_t;
#define __thiscall
#define __fastcall
#define __forceinline inline
#define EDX
#endif
using UInt8=unsigned char;using UInt16=unsigned short;using SInt32=std::int32_t;
static_assert(sizeof(UInt32)==4);
struct NiVector3{float x=0,y=0,z=0;};struct NiMatrix33{float cr[3][3]={};};
struct NiAVObject{};struct NiNode:NiAVObject{};
std::vector<std::string> events;
void Event(const char*s){events.push_back(s);}void Log(const char*,...){Event("log");}
LONG InterlockedExchange(volatile LONG*p,LONG x){LONG old=*p;*p=x;return old;}
LONG InterlockedCompareExchange(volatile LONG*p,LONG x,LONG expected){LONG old=*p;if(old==expected)*p=x;return old;}
LONG InterlockedIncrement(volatile LONG*p){return ++*p;}
#include "drivables/IdleQueue.h"
class Actor;struct AnimData;
uintptr_t NativeAddress(uintptr_t);
template<class R=void,class... A>R ThisCall(uintptr_t address,void*self,A...args){return ((R(__thiscall*)(void*,A...))NativeAddress(address))(self,args...);}
struct NiControllerSequence{enum{kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut,kState_TransSource,kState_TransDest};UInt32 state=kState_Animating;const char*sequenceName="horse_pack/seat";LONG m_uiRefCount=0;};
using BSAnimGroupSequence=NiControllerSequence;
void NiReleaseObject(NiControllerSequence*s){assert(s->m_uiRefCount>0);--s->m_uiRefCount;}
template<class T>struct NiTArray{T*data=nullptr;UInt16 firstFreeEntry=0;};
struct NiControllerManager{NiTArray<NiControllerSequence*>sequences;};
class TESForm{public:UInt32 refID=0;bool actorType=false;bool IsActor(){return actorType;}};
struct Cell{UInt32 refID=17;bool attached=true,interior=false;void*worldSpace=(void*)1;bool IsAttached(){return attached;}bool IsInterior(){return interior;}};
using TESObjectCELL=Cell;
class TESObjectREFR:public TESForm{public:Cell*parentCell=nullptr;};
class TESIdleForm:public TESForm{};
struct AnimIdle{TESIdleForm*idleForm=nullptr;NiControllerSequence*agSequence=nullptr;UInt32 sequenceID=7;};
struct AnimData{Actor*actor=nullptr;NiNode*nSceneRoot=nullptr;NiControllerManager*controllerMngr=nullptr;unsigned byte0CD=0;AnimIdle*idleAnim=nullptr;AnimIdle*queuedIdleAnim=nullptr;NiControllerSequence*animSequence[8]={};
SDK_STOP
};
class BaseProcess{public:unsigned processLevel=0;AnimData*data=nullptr;AnimData*GetAnimData(){return data;}};
class Actor:public TESObjectREFR{public:Actor(){actorType=true;}BaseProcess*baseProcess=nullptr;NiNode*root=nullptr;bool deleted=false,disabled=false;
 bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}NiNode*GetRefNiNode(){return root;}};
class PlayerCharacter:public Actor{public:AnimData*animData1stPerson=nullptr;static PlayerCharacter*singleton;static PlayerCharacter*GetSingleton(){return singleton;}};
PlayerCharacter*PlayerCharacter::singleton=nullptr;
#include "drivables/RideContinuation.h"
#include "drivables/SessionLimits.h"
#include "drivables/HorseAction.h"
#include "drivables/HorseSlope.h"
#include "drivables/HorsePivotTrace.h"
#include "drivables/HorseAffinity.h"
#include "drivables/HorseRearJump.h"
#include "drivables/HorseRearJumpAssets.h"
namespace HorsePivotNative{bool Stop(AnimData*data,TESIdleForm*form,TESIdleForm* = nullptr){if(data&&data->idleAnim&&data->idleAnim->idleForm==form)data->StopIdle();return true;}}
namespace IdleCleanup {
template<class Ours>bool Owns(AnimData*d,Ours ours){return d&&((d->idleAnim&&ours(d->idleAnim->idleForm))||(d->queuedIdleAnim&&ours(d->queuedIdleAnim->idleForm)));}
template<class Ours>void Release(AnimData*d,Ours ours){if(Owns(d,ours))d->StopIdle();}
void StopForm(AnimData*d,TESIdleForm*f){Release(d,[f](TESIdleForm*x){return x==f;});}
}
namespace HorseHoofContact{void Clear(unsigned){}void Reset(const char*){}}
namespace HorseInertia{void Clear(unsigned){}}
namespace HorseMotion{void Clear(unsigned){}}
namespace HorseLife{void Clear(unsigned){}}
namespace HorseReins{void Clear(unsigned){}}
namespace HorseReinHold{void Clear(unsigned){}}
namespace HorseSaddleGun{void Tick(unsigned,float){}template<class...A>void Apply(unsigned,A...){}void Clear(unsigned){}}
#include "drivables/HorseHitLayer.h"
namespace Drivables::HorseHitLayer{bool Begin(unsigned,unsigned,float){return false;}bool Playing(unsigned){return false;}void Stop(unsigned,unsigned){}}
void Callback();bool careCallback=false;
namespace Drivables{
namespace HorseStandingGround{
struct Pose{float pitch=0,roll=0,height=0;std::uintptr_t root=0;};
void Release(unsigned){}bool Take(unsigned,Pose&){return false;}bool Return(unsigned,const Pose&){return false;}}
 namespace HorseMovingCare{void Cancel(unsigned,bool immediate){assert(immediate);if(careCallback)Callback();}}
 struct Bank{bool driving=true,active=true;UInt32 vehID=77;struct{bool mountRiderAnim=true;}cfg;}banks[2];Bank*s_cur=&banks[0];unsigned s_cycleAPGeneration=1;
 #define s_driving (s_cur->driving)
 #define s_driveActive (s_cur->active)
 #define s_vehRefID (s_cur->vehID)
 std::map<UInt32,TESForm*>forms;
 TESForm*LookupForm(UInt32 id){auto i=forms.find(id);return i==forms.end()?nullptr:i->second;}
 TESObjectREFR*ResolveVehicleRef(UInt32 id){return static_cast<TESObjectREFR*>(LookupForm(id));}
 Bank&s_playerSession=banks[0];unsigned s_playerRideGeneration=1;
 UInt32 rootMotion[kMaxAiSessions+1]={};void SetLivingMountRootMotionRef(unsigned slot,UInt32 id){assert(slot<kMaxAiSessions+1);rootMotion[slot]=id;Event("root motion");}
TOKEN
}
PlayerCharacter rider,replacementRider;Actor horse,replacementHorse;
BaseProcess riderProcess,horseProcess,replacementProcess;AnimData riderData,horseData,replacementData,firstData;
NiNode riderRoot,horseRoot;Cell cell;
bool __fastcall NativeDeactivate(NiControllerSequence*seq EDX,float seconds,bool transition){assert(seconds==0&&!transition);Event("deactivate");seq->state=0;return true;}
namespace HorseAnimTrace{void End(const char*){Event("trace end");}}
namespace HorseMount{
TYPES
static Rider s_player,s_ai[Drivables::kMaxAiSessions];
static TESIdleForm*s_forms[kClipCount]={},*s_actionRiderForms[kActionCount]={},*s_actionHorseForms[kActionCount]={},*s_deathRiderForms[kDeathClipCount]={},*s_deathHorseForms[kDeathClipCount]={},*s_hitRiderForms[kHitClipCount]={},*s_hitHorseForms[kHitClipCount]={},*s_tetherForms[kTetherClipCount]={};
static bool s_buildAttempted=true,s_buildOk=true;static bool BuildForms(){Event("build forms");s_buildAttempted=true;return s_buildOk;}
constexpr float kMountSeconds=1.666667f,kMountHandover=.1f;
static volatile LONG s_activeSnapshot=0;
constexpr UInt32 kDeathSlots=16;static volatile LONG s_deathHolds[kDeathSlots]={};
void ResetFirstPersonBones(){Event("reset first-person bones");}
void ResetVisual(Rider&r,Actor*){Event("reset visual");r.visualActive=false;r.visualPivot=nullptr;}
void SetVisibility(Rider&,Actor*,bool shown){assert(shown);Event("show rider");}
HELPERS
}
using namespace HorseMount;using namespace Drivables;
TESIdleForm seat,actionRider,actionHorse,hitRider,hitHorse,plainHorse,foreign;
AnimIdle activeRider,activeHorse,queuedRider,queuedHorse;
NiControllerSequence riderSequence,horseSequence,extra[4];NiControllerSequence*sequenceSlots[6];NiControllerManager manager;
AnimData*allocated=nullptr;unsigned mutation=0,eventAt=1,eventCount=0,postEventIndex=0,checks=0,failures=0,branch=0,route=0;
bool veto=false,freed=false,captured=false;
Rider sentinels[kMaxAiSessions+1];UInt32 rootSentinels[kMaxAiSessions+1];
Rider&Selected(){return route==2||route==3?s_ai[0]:s_player;}
NiControllerSequence heldSeat;
RELOAD
void Mark(){
 auto seed=[](Rider&r){r.active=true;r.riderRefID=20;r.horseRefID=77;r.requests=91;r.retry=9;r.current=&foreign;r.currentClip=kGallop;r.desiredClip=kTrot;r.poseEverActive=true;r.visualActive=true;r.hitActive=true;r.hitClip=kHitRight;r.deathActive=true;r.action.id=kRear;r.action.elapsed=9;r.mountHold=7;r.suspended=true;r.swingHold=8;r.pat.active=true;r.lastPOV=2;};
 seed(s_player);for(auto&r:s_ai)seed(r);
 std::memcpy(&sentinels[0],&s_player,sizeof(Rider));for(unsigned i=0;i<kMaxAiSessions;++i)std::memcpy(&sentinels[i+1],&s_ai[i],sizeof(Rider));
 for(unsigned i=0;i<kMaxAiSessions+1;++i)rootSentinels[i]=rootMotion[i]=900+i;captured=true;
}
void Callback(){
 ++eventCount;Event(veto?"stop event veto":"stop event allow");if(!mutation||eventCount!=eventAt)return;
 switch(mutation){
 case 1:s_cur=&banks[1];break;case 2:++s_cycleAPGeneration;break;case 3:s_driving=false;break;case 4:s_driveActive=false;break;case 5:s_vehRefID=88;break;
 case 6:forms[20]=&replacementRider;break;case 7:forms.erase(20);break;case 8:forms[77]=&replacementHorse;break;case 9:forms.erase(77);break;
 case 10:rider.baseProcess=&replacementProcess;break;case 11:rider.baseProcess=nullptr;break;case 12:horse.baseProcess=&replacementProcess;break;case 13:horse.baseProcess=nullptr;break;
 case 14:riderProcess.data=&replacementData;break;case 15:riderProcess.data=nullptr;break;case 16:horseProcess.data=&replacementData;break;case 17:horseProcess.data=nullptr;break;
 case 18:++s_cycleAPGeneration;s_cur=&banks[0];s_driving=s_driveActive=true;s_vehRefID=77;break;
 case 19:riderProcess.data=&replacementData;delete allocated;allocated=nullptr;freed=true;break;
 case 20:horseProcess.data=&replacementData;delete allocated;allocated=nullptr;freed=true;break;
 default:std::abort();
 }
 Mark();postEventIndex=(unsigned)events.size();
}
void __fastcall NativeStop(AnimData*data EDX,bool dropQueue,bool force){
 assert(dropQueue&&!force);Event(data->actor==&rider?"rider stop":"horse stop");
 for(AnimIdle**record:{&data->idleAnim,&data->queuedIdleAnim}){
  if(!*record)continue;unsigned slot=(*record)->sequenceID;if(slot==20)slot=1;else if(slot==21)slot=4;assert(slot<8);
  if((*record)->agSequence&&(*record)->agSequence==data->animSequence[slot]){
   unsigned state=(*record)->agSequence->state;if(state==2||state==5){Event("ease refusal");return;}
   Callback();if(freed)return;if(!veto)data->animSequence[slot]=nullptr;
  }
  *record=nullptr;
 }
}
uintptr_t NativeAddress(uintptr_t address){assert(address==0x498910);return(uintptr_t)&NativeStop;}
void Reset(unsigned b,unsigned r=0){
 if(allocated){delete allocated;allocated=nullptr;}branch=b;route=r;mutation=eventCount=postEventIndex=0;eventAt=1;veto=freed=captured=careCallback=false;
 banks[0]={};banks[1]={};s_cur=&banks[0];s_cycleAPGeneration=1;forms.clear();rider={};horse={};replacementRider={};replacementHorse={};
 rider.refID=replacementRider.refID=20;horse.refID=replacementHorse.refID=77;rider.baseProcess=&riderProcess;horse.baseProcess=&horseProcess;
 riderProcess={};horseProcess={};replacementProcess={};riderProcess.data=&riderData;horseProcess.data=&horseData;replacementProcess.data=&replacementData;
 riderData={};horseData={};replacementData={};firstData={};riderData.actor=&rider;horseData.actor=&horse;riderData.nSceneRoot=&riderRoot;horseData.nSceneRoot=&horseRoot;
 rider.root=&riderRoot;horse.root=&horseRoot;cell={};rider.parentCell=horse.parentCell=&cell;rider.animData1stPerson=&firstData;PlayerCharacter::singleton=&rider;
 forms[20]=&rider;forms[77]=&horse;seat.refID=100;actionRider.refID=101;actionHorse.refID=102;hitRider.refID=103;hitHorse.refID=104;plainHorse.refID=105;foreign.refID=106;
 s_forms[kIdle]=&seat;s_forms[kMountLeft]=&seat;s_actionRiderForms[kRear]=&actionRider;s_actionHorseForms[kRear]=&actionHorse;s_hitRiderForms[0]=&hitRider;s_hitHorseForms[0]=&hitHorse;s_tetherForms[0]=&plainHorse;
 s_player=Rider();s_player.player=true;for(unsigned i=0;i<kMaxAiSessions;++i){s_ai[i]=Rider();s_ai[i].slot=i+1;}
 auto&state=Selected();state.active=true;state.riderRefID=20;state.horseRefID=77;state.requests=5;state.current=&seat;state.visualActive=true;state.poseEverActive=true;state.swingHold=3;state.lastPOV=2;
 if(branch==0)state.action.id=kRear;if(branch==1){state.hitActive=true;state.hitClip=0;}
 riderSequence={};horseSequence={};activeRider={branch==0?&actionRider:branch==1?&hitRider:&seat,&riderSequence,7};activeHorse={branch==0?&actionHorse:branch==1?&hitHorse:&plainHorse,&horseSequence,7};
 riderData.idleAnim=&activeRider;horseData.idleAnim=&activeHorse;riderData.animSequence[7]=&riderSequence;horseData.animSequence[7]=&horseSequence;queuedRider={&foreign,nullptr,7};queuedHorse={&foreign,nullptr,7};
 manager={};for(unsigned i=0;i<4;++i)extra[i]={};extra[0].sequenceName="horse_pack/outgoing";extra[1].sequenceName="foreign";extra[2].sequenceName=nullptr;extra[3].state=0;
 sequenceSlots[0]=nullptr;sequenceSlots[1]=&extra[0];sequenceSlots[2]=&extra[1];sequenceSlots[3]=&extra[2];sequenceSlots[4]=&extra[3];sequenceSlots[5]=&riderSequence;manager.sequences={sequenceSlots,6};riderData.controllerMngr=&manager;
 for(unsigned i=0;i<kMaxAiSessions+1;++i)rootMotion[i]=70+i;for(auto&hold:s_deathHolds)hold=0;s_deathHolds[0]=77;s_activeSnapshot=1;s_buildAttempted=s_buildOk=true;
 if(route==3){s_ai[1].active=true;s_ai[1].horseRefID=77;s_ai[1].riderRefID=20;}
 events.clear();
}
void Run(){if(route==0)EndRider(s_player,&rider);else if(route==1)BeginRider(s_player,&rider,&horse,true);else if(route==2)AiEnd(0);else if(route==3)AiEndAll();else End(&rider);}
bool Same(){if(!captured||std::memcmp(&s_player,&sentinels[0],sizeof(Rider)))return false;for(unsigned i=0;i<kMaxAiSessions;++i)if(std::memcmp(&s_ai[i],&sentinels[i+1],sizeof(Rider)))return false;return !std::memcmp(rootMotion,rootSentinels,sizeof rootMotion);}
void Check(bool okay,const char*name){++checks;if(!okay){++failures;printf("FAIL %s route=%u branch=%u mutation=%u event=%u\n",name,route,branch,mutation,eventAt);}}
void Dump(){auto&r=Selected();printf("state %u %u %d %lu %lu %u %u %lu %.2f %d %d %u %d %u\n",route,branch,r.active,(unsigned long)r.riderRefID,(unsigned long)r.horseRefID,unsigned(r.desiredClip),unsigned(r.currentClip),(unsigned long)r.requests,r.retry,r.poseEverActive,r.hitActive,unsigned(r.action.id),r.visualActive,eventCount);for(auto&e:events)printf("  %s\n",e.c_str());}
void Valid(){
 for(unsigned route=0;route<5;++route)for(unsigned branch=0;branch<3;++branch)for(unsigned mode=0;mode<8;++mode){Reset(branch,route);
  if(mode==1)veto=true;if(mode==2)riderSequence.state=horseSequence.state=2;if(mode==3)riderSequence.state=horseSequence.state=5;
  if(mode==4){riderData.queuedIdleAnim=&queuedRider;horseData.queuedIdleAnim=&queuedHorse;}
  if(mode==5){cell.attached=false;}
  if(mode==6){riderData.idleAnim=nullptr;horseData.idleAnim=nullptr;}
  if(mode==7){s_driving=s_driveActive=false;}
  Run();Dump();
 }
 Reset(2);EndRider(s_player,nullptr);Dump();Reset(2);AiEnd(99);Dump();puts("valid controls pass");
}
void Reentry(){
 for(unsigned m=1;m<=18;++m){Reset(2);careCallback=true;mutation=m;SeedHold();Run();Check(Same()&&events.size()==postEventIndex,"moving care detach callback invalidates mounted teardown");Check(HoldReleased(),"early teardown return releases the reload seat hold");}
 for(bool refuse:{false,true})for(unsigned r=0;r<5;++r)for(unsigned b=0;b<3;++b)for(unsigned edge=1;edge<=2;++edge)for(unsigned m=1;m<=18;++m){Reset(b,r);veto=refuse;mutation=m;eventAt=edge;SeedHold();Run();Check(Same(),"pair sentinel preserved");Check(HoldReleased(),"early teardown return releases the reload seat hold");Check(eventCount==edge&&events.size()==postEventIndex,"no subsequent work");}
 for(unsigned m:{10u,11u,14u,15u}){Reset(0);rider.animData1stPerson=&riderData;mutation=m;Run();Check(Same()&&events.size()==postEventIndex,"null body getter still protects actor");}
 for(unsigned which:{19u,20u})for(unsigned b=0;b<3;++b){Reset(b);mutation=which;allocated=new AnimData(which==19?riderData:horseData);if(which==19)riderProcess.data=allocated;else horseProcess.data=allocated;Run();Check(freed&&Same()&&events.size()==postEventIndex,"freed pair data");}
 printf("HorseRiderEndLifetime %u checks, %u failures\n",checks,failures);
}
int main(int argc,char**argv){assert(argc==2);if(!strcmp(argv[1],"valid"))Valid();else if(!strcmp(argv[1],"reentry"))Reentry();else if(!strcmp(argv[1],"baseline-red")){Reset(0);mutation=18;Run();Check(Same(),"same-slot restart survives");printf("baseline checks=%u failures=%u\n",checks,failures);}else if(!strcmp(argv[1],"uaf")){Reset(0);mutation=20;allocated=new AnimData(horseData);horseProcess.data=allocated;Run();Check(Same(),"freed horse data");}else std::abort();return failures?1:0;}
'''

def make(old):
    source=read('drivables/HorseMount.cpp',old);core=read('Drivables.cpp',old)
    output=PREFIX.replace('SDK_STOP',block((ROOT/'nvse/GameProcess.h').read_text(),'__forceinline void StopIdle()'))
    tokens=['RideContinuation::Token RideContinuation::Capture(','bool RideContinuation::Current(']
    if not old:tokens+=['RideContinuation::PlayerToken RideContinuation::CapturePlayer(','bool RideContinuation::CurrentPlayer(']
    output=output.replace('TOKEN','\n'.join(block(core,x) for x in tokens))
    types='\n'.join(block(source,x)+';' for x in ['enum Clip :','enum Action :','enum DeathClip :','enum HitClip :','enum TetherClip :','struct Entry\n','struct MountedPat\n','struct Rider\n','static const Entry kEntries[kClipCount]'])
    output=output.replace('TYPES',types)
    output=output.replace('RELOAD','void SeedHold(){}bool HoldReleased(){return true;}' if old else 'void SeedHold(){heldSeat={};heldSeat.m_uiRefCount=2;Selected().reloadSeat=&heldSeat;Selected().reloadHold=true;}bool HoldReleased(){return heldSeat.m_uiRefCount==1&&!Selected().reloadSeat&&!Selected().reloadHold;}')
    symbols=['static AnimData* StableActorAnimData(','static bool StableAiPair(','static AnimData* BodyAnimData(','static AnimData* HorseAnimData(','static bool IsOurs(','static bool IsHorseAction(','static void ForgetHorseSlope(','static void ForgetVisual(','static void ClearCurrentActionState(','static void ResetActionState(','static bool FormOwned(','static void ClearHitState(','static bool SetDeathHold(']
    if not old:symbols.append('static void EndReloadHold(')
    helpers='\n'.join(block(source,x) for x in symbols)
    if 'struct PairContinuation' in source:
        helpers+='\n'+block(source,'struct PairContinuation')+';\n'+block(source,'static PairContinuation CapturePair(')
    helpers+='\n'+block(source,('static void ' if old else 'static bool ')+'StopActionForms(')
    helpers+='\n'+block(source,('static void ' if old else 'static bool ')+'StopHitForms(')
    deactivate=block(source,'static void DeactivateRiderSequences(')
    assert deactivate.count('0x4EFDC0')==1
    helpers+='\n'+deactivate.replace('0x4EFDC0','(uintptr_t)&NativeDeactivate')
    helpers+='\n'+block(source,('static void ' if old else 'static bool ')+'EndRider(Rider& r, Actor* rider)\n')
    helpers+='\n'+block(source,'static bool BeginRider(')+'\n'+block(source,'static Rider* AiRider(')
    if 'static bool EndAiRider(' in source:helpers+='\n'+block(source,'static bool EndAiRider(')
    helpers+='\n'+'\n'.join(block(source,x) for x in ['void AiEnd(unsigned index)','void AiEndAll()','void End(PlayerCharacter* pc)'])
    return output.replace('HELPERS',helpers)

def win(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
def build(cpp,exe,flags):
    if not a.native:
        subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True);return
    bat=exe.with_suffix('.bat');command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+win(ROOT),win(cpp),'/Fe:'+win(exe)])
    bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n')
    subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=WORK,check=True)
for old in [True,False]:(WORK/('baseline.cpp' if old else 'candidate.cpp')).write_text(make(old))
modes=[('win32',['/O2','/fp:precise']),('win32_rtc',['/Od','/RTC1'])] if a.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]
for name,flags in modes:
    exes=[]
    for label in ['baseline','candidate']:
        exe=WORK/(label+'_'+name+('.exe' if a.native else ''));build(WORK/(label+'.cpp'),exe,flags);exes.append(exe)
    valid=[subprocess.check_output([str(exe),'valid'],text=True) for exe in exes]
    assert valid[0]==valid[1],''.join(difflib.unified_diff(valid[0].splitlines(True),valid[1].splitlines(True)))
    (WORK/(name+'_valid.txt')).write_text(valid[1])
    red=subprocess.run([str(exes[0]),'baseline-red'],capture_output=True,text=True);assert red.returncode==1,red.stdout+red.stderr;(WORK/(name+'_baseline_red.txt')).write_text(red.stdout+red.stderr)
    green=subprocess.run([str(exes[1]),'reentry'],capture_output=True,text=True);assert green.returncode==0,green.stdout+green.stderr;(WORK/(name+'_candidate.txt')).write_text(green.stdout+green.stderr)
    if name=='sanitized':
        red=subprocess.run([str(exes[0]),'uaf'],capture_output=True,text=True);assert red.returncode and 'heap-use-after-free' in red.stderr,red.stdout+red.stderr;(WORK/'baseline_uaf.txt').write_text(red.stdout+red.stderr)
    print(name,'matched',len(valid[1].splitlines()),'valid trace records;',green.stdout.strip())
