"""Actual paired-stop callers and frame routing at the verified native stop event."""
from pathlib import Path
import argparse
import ast
import difflib
import re
import subprocess

ROOT=Path(__file__).resolve().parents[1]
BASELINE='3dfe7321'
p=argparse.ArgumentParser();p.add_argument('--source-root',type=Path,default=ROOT);p.add_argument('--native',action='store_true');args=p.parse_args()
WORK=ROOT/'build/core_to_10000/horse_pair_callers/replay'/('native' if args.native else 'host');WORK.mkdir(parents=True,exist_ok=True)

def read(name,old=False):
    return subprocess.check_output(['git','show',BASELINE+':'+name],cwd=ROOT,text=True) if old else (args.source_root/name).read_text()

def block(s,m):
    start=s.index(m);opening=s.index('{',start);depth=0
    for item in re.finditer(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]',s[opening:],re.S):
        if item.group()=='{':depth+=1
        elif item.group()=='}':
            depth-=1
            if not depth:return s[start:opening+item.end()]
    raise AssertionError(m)

#the prior actual-token harness supplies only its inert fixture and callback model.
tree=ast.parse((ROOT/'tests/HorseRiderEndLifetimeHarness.py').read_text())
BASE=ast.literal_eval(next(n.value for n in tree.body if isinstance(n,ast.Assign) and any(isinstance(t,ast.Name) and t.id=='PREFIX' for t in n.targets)))
COMMON=BASE[:BASE.index('using namespace HorseMount;')]
COMMON='namespace Drivables::HorseExitLeanTrace { void Clip(const char*){} }\n'+COMMON
COMMON=COMMON.replace('#include <cassert>', '#include <cassert>\n#include <atomic>')
COMMON=COMMON.replace('struct NiControllerSequence{','struct NiControllerSequence{enum{kSequence_Movement=0};enum{kCycle_Loop,kCycle_Reverse,kCycle_Clamp};float lastScaledTime=0,beginKeyTime=0,endKeyTime=1;float weight=1,startTime=0,endTime=0;UInt32 cycleType=kCycle_Loop;float frequency=1;')
COMMON=COMMON.replace('class TESIdleForm:public TESForm{};','class TESIdleForm:public TESForm{public:struct{unsigned groupFlags=7;}data;struct{struct{const char*m_data="fixture.kf";}nifPath;}anim;};')
COMMON=COMMON.replace('SDK_STOP','SDK_STOP\nSDK_PLAY')
COMMON=COMMON.replace('struct AnimData{Actor*actor', 'struct AnimData{enum{kSequence_Movement=0};float timePassed=0;Actor*actor')
COMMON=COMMON.replace('class BaseProcess{public:', 'class BaseProcess{public:void*queuedEquipList=nullptr;bool IsWeaponOut(){return false;}bool GetWantsWeaponOut(){return false;}')
COMMON=COMMON.replace('class BaseProcess{public:', 'using SInt16=short;enum{kAnimAction_Equip_Weapon=1,kAnimAction_Unequip_Weapon=2,kAnimAction_Reload=9,kAnimAction_ReloadLoopStart=15,kAnimAction_ReloadLoopEnd=16,kAnimAction_ReloadLoop=17};\nclass BaseProcess{public:SInt16 GetCurrentAction(){return 0;}')
COMMON=COMMON.replace('class Actor:public TESObjectREFR', 'using MiddleHighProcess=BaseProcess;\nnamespace HorseGunPose{bool WeaponChangeQueued(const BaseProcess*){return false;}}\nclass Actor:public TESObjectREFR')
COMMON=COMMON.replace('class BaseProcess{public:', 'class BaseProcess;void TraceGetter(BaseProcess*);\nclass BaseProcess{public:').replace('AnimData*GetAnimData(){return data;}', 'AnimData*GetAnimData(){TraceGetter(this);return data;}')
COMMON=COMMON.replace('#include "drivables/HorseSlope.h"','#include "drivables/HorseSlope.h"\n#include "drivables/LivingMount.h"\n#include "drivables/HorseMount.h"\n#include "drivables/HorseRearJump.h"\n#include "drivables/HorseRearJumpAssets.h"')
COMMON=COMMON.replace('struct Bank{bool driving', 'struct Bank{struct{float steer=0,throttle=0;}actions;struct{float speed=3;}planarMotion;struct{float yawRate=4;}mountMotion;bool driving')
COMMON=COMMON.replace('bool mountRiderAnim=true;', 'bool mountRiderAnim=true,mountRiderPhaseCarry=true,mountRearJump=false,mountContinuousCanter=false,horseAppearance=true,livingMount=true;')
COMMON=COMMON.replace(' struct Bank{', ' namespace MountAbility{template<class C> bool HorseBody(const C& c){return c.livingMount&&c.horseAppearance;}template<class C> bool SaddleGun(const C& c){return HorseBody(c);}template<class C> bool Care(const C& c){return HorseBody(c);}}\n struct Bank{',1)
COMMON=COMMON.replace('class BaseProcess{public:', 'struct bhkCharacterController{struct{unsigned hkState=0;}chrContext;};namespace hkpCharacterState{enum{kState_OnGround=0};}\nclass BaseProcess{public:bhkCharacterController*GetCharacterController(){static bhkCharacterController c;return &c;}')
COMMON=COMMON.replace('bool IsDeleted(){return deleted;}', 'bool inWater=false;bool GetDead(){return false;}bool GetHasKnockedState(){return false;}bool IsDeleted(){return deleted;}')
COMMON=COMMON.replace('TOKEN\n}', '''bool s_dbSwing=false;
namespace MountedMelee{bool Active(){return false;}}
namespace HorseTravel{unsigned CurrentGeneration(){return 1;}bool CurrentBinding(unsigned,unsigned){return true;}}
namespace HorseVoice{enum{Alarm};void Reserve(unsigned,unsigned,float){}}
bool DriveByArmed(PlayerCharacter*){return false;}
void SetSequenceFrequency(BSAnimGroupSequence*,float){Event("sequence frequency");}
enum{kCreatureSound_Auxiliary1};bool PlayCreatureSound(TESObjectREFR*,int,bool,bool){Event("creature sound");return true;}
void PlayAttachedVehicleSound(const char*){Event("attached sound");}
TOKEN
}''')
COMMON=COMMON.replace('namespace HorseAnimTrace{void End(const char*){Event("trace end");}}', '''namespace HorseAnimTrace{struct Frame{int control=0;float driveDt=0,speed=0,yawRate=0;unsigned group=0,action=0,desiredClip=0;bool grounded=false,airborne=false,controllerValid=false,takeoff=false;struct{float keySteer=0,throttle=0,slopePitch=0,slopeRoll=0;}steering;}frame;Frame*Current(){Event("trace current");return &frame;}void End(const char*){Event("trace end");}}''')
COMMON=COMMON.replace('namespace HorseMount{\nTYPES','''namespace IdleQueue{
bool Live(AnimData*d,Actor*a){return d&&a&&d->actor==a&&d->nSceneRoot&&!d->byte0CD;}
bool Available(AnimData*d,Actor*a){return Live(d,a)&&!d->queuedIdleAnim;}
bool Playing(AnimData*d,const TESIdleForm*f){return d&&d->idleAnim&&d->idleAnim->idleForm==f&&d->idleAnim->agSequence;}
bool Request::Bind(AnimData*){return false;}
bool Request::Observe(AnimData*,float,bool){return true;}
bool Request::Ready(AnimData*d,Actor*a)const{return Available(d,a);}
bool Request::Submit(AnimData*d,TESIdleForm*f,bool){assert(!d->queuedIdleAnim);d->PlayIdle(f);return true;}
bool Record::Matches(const AnimIdle*live)const{return live&&live==idle&&live->idleForm==form;}
void Request::Withdraw(AnimData*d){assert(queued.Matches(d->queuedIdleAnim));d->queuedIdleAnim=nullptr;}
}
namespace HorseMount{
TYPES''')
COMMON=COMMON.replace('HELPERS', '''static bool HorseWasMoving(Actor*){return false;}
static bool s_deathBuildAttempted=true,s_deathBuildOk=true;
static bool BuildDeathForms(){Event("build death forms");return true;}
static const char*s_lastActionName=nullptr;
void ResetHorseSlope(Rider&r){Event("reset slope");r.slopeWritten=false;}
void UpdateSlope(Rider&r,const Signals&,float){Event("slope");r.slopeLogWait=5;}
bool AiSceneReady(Rider&,Actor*,TESObjectREFR*){Event("ai ready");return true;}
void StopPat(Rider&,Actor*,bool,const char*){Event("stop pat");}
bool UpdatePat(Rider&,Actor*,TESObjectREFR*,const Signals&,float){return false;}
BSAnimGroupSequence*FormSequence(AnimData*d,TESIdleForm*f){if(!d||!f)return nullptr;if(d->idleAnim&&d->idleAnim->idleForm==f)return d->idleAnim->agSequence;if(d->queuedIdleAnim&&d->queuedIdleAnim->idleForm==f)return d->queuedIdleAnim->agSequence;return nullptr;}
bool SequenceActive(BSAnimGroupSequence*s){return s&&s->state!=NiControllerSequence::kState_Inactive;}
BSAnimGroupSequence*RiderSequence(const Rider&r,AnimData*d){return FormSequence(d,r.current);}
void SetSequenceFrequency(const Rider&,AnimData*,float){Event("rider frequency");}
void UpdateGaitPhase(Rider&,BSAnimGroupSequence*,BSAnimGroupSequence*){Event("gait phase");}
bool Request(Rider&r,AnimData*d,UInt8 clip){Event("request gait");if(!d)return false;r.currentClip=clip;r.current=s_forms[clip];d->PlayIdle(r.current);return true;}
HELPERS''')
COMMON=COMMON.replace('namespace HorseMount{\nTYPES','unsigned GetTickCount(){return 0;}\nnamespace HorseMount{\nTYPES')
COMMON=COMMON.replace('namespace HorseMount{\nTYPES', '''#include "drivables/HorsePivotTrace.h"
namespace HorsePivotTrace {Snapshot Capture(AnimData*,TESIdleForm*,bool){return {};}void Observe(State&,const Frame&,bool){}}
namespace HorsePivotNative {bool Active(AnimData*,bool){assert(false);return false;}bool Ready(AnimData*){assert(false);return false;}}
namespace HorseAnimClock {
void SeedPhase(NiControllerSequence*,float,float){}
void SeedJump(BSAnimGroupSequence*,float,float){}
float JumpFlightRate(BSAnimGroupSequence*,BSAnimGroupSequence*,float){return 1;}
}
namespace HorseMotion {bool Prepared(Actor*,unsigned){assert(false);return false;}unsigned GaitForGroup(unsigned){assert(false);return 0;}bool Ready(){assert(false);return false;}unsigned StraightGroup(unsigned){assert(false);return 0;}}
namespace Drivables::Hints {void Used(const char*){}}
namespace HorseMount{
TYPES''')
COMMON=COMMON.replace('static TESIdleForm*s_forms[', 'static std::atomic<bool>s_seatLoopsReady{true};\nstatic TESIdleForm*s_soloForms[kSoloClipCount]={};\nstatic TESIdleForm*s_forms[')
COMMON=COMMON.replace('void UpdateSlope(Rider&', 'void ReleaseSwing(uint32_t){}Drivables::MountedMelee::PoseStatus ReadSwing(uint32_t){return {};}\nvoid UpdateSlope(Rider&')
COMMON=COMMON.replace('void UpdateSlope(Rider&', 'void UpdateMotion(Rider&,Actor*,TESObjectREFR*,const Signals&,float){}\nvoid UpdateSlope(Rider&')

DRIVER=BASE[BASE.index('using namespace HorseMount;'):BASE.index('void Run()')]
assert DRIVER.count('RELOAD\n')==1
DRIVER=DRIVER.replace('RELOAD\n','')
DRIVER=DRIVER.replace('using namespace HorseMount;using namespace Drivables;', 'using namespace HorseMount;using namespace Drivables;\nbool traceGetters=false;std::vector<char>getterOrder;void TraceGetter(BaseProcess*p){if(traceGetters)getterOrder.push_back(p==&riderProcess?\'R\':p==&horseProcess?\'H\':\'X\');}')
DRIVER=DRIVER.replace('return route==2||route==3?s_ai[0]:s_player;', 'return route==8||route==9||route==11?s_ai[0]:s_player;')
DRIVER=DRIVER.replace('if(route==3){s_ai[1].active=true;s_ai[1].horseRefID=77;s_ai[1].riderRefID=20;}','')
DRIVER=DRIVER.replace('uintptr_t NativeAddress(uintptr_t address){assert(address==0x498910);return(uintptr_t)&NativeStop;}', '''bool replaceRoot=false;unsigned plays=0;void __fastcall NativePlay(AnimData*d EDX,TESIdleForm*f,Actor*a,unsigned flags,unsigned priority){assert(d->actor==a&&flags==(f->data.groupFlags&0x3F)&&priority==3);++plays;if(replaceRoot&&d==&riderData)horseData.nSceneRoot=nullptr;Event(d->actor==&rider?"rider play":"horse play");}
uintptr_t NativeAddress(uintptr_t address){if(address==0x497F20)return(uintptr_t)&NativePlay;assert(address==0x498910);return(uintptr_t)&NativeStop;}''')

MAIN=r'''
TESIdleForm deathRider,deathHorse;
Signals signals={LivingMount::kIdleGroup,1,false,true,true,false,true,false,0,0,false};bool answer=false;
void Setup(unsigned which,unsigned mode=0){unsigned branch=which==1||which==3||which==6||which==8?1:which==2?2:0;Reset(branch,which);
 auto&r=Selected();r.hitActive=branch==1;r.hitClip=branch==1?0:kNoHitClip;r.hitElapsed=8;r.action.id=branch==0?kJumpCanter:kActionCount;r.actionStopping=branch==0;r.actionStopRetry=0;r.actionStopElapsed=3;r.action.elapsed=1;r.actionClearFrames=0;r.pendingAction=kActionCount;r.idleSeconds=7;r.pat.active=false;
 s_actionRiderForms[kJumpCanter]=&actionRider;s_actionHorseForms[kJumpCanter]=&actionHorse;
 s_deathBuildAttempted=s_deathBuildOk=true;for(unsigned i=0;i<kDeathClipCount;++i){s_deathRiderForms[i]=&deathRider;s_deathHorseForms[i]=&deathHorse;}
 if(which==0)r.hitActive=false;if(which==1){r.action.id=kActionCount;r.hitActive=true;}if(which==2){r.action.id=kActionCount;r.hitActive=false;}
 if(which==10||which==11){s_cur->cfg.mountRiderAnim=false;}
 if(mode==1)veto=true;if(mode==2)riderSequence.state=horseSequence.state=NiControllerSequence::kState_EaseIn;if(mode==3)riderSequence.state=horseSequence.state=NiControllerSequence::kState_TransDest;
 if(mode==4){riderData.queuedIdleAnim=&queuedRider;horseData.queuedIdleAnim=&queuedHorse;}
 if(mode==5){riderData.idleAnim=nullptr;horseData.idleAnim=nullptr;}
 if(mode==6){riderProcess.data=nullptr;}
 if(mode==7){horseProcess.data=nullptr;}
 if(mode==8){r.active=false;}
 if(mode==9){r.pendingAction=kRear;r.pendingGrounded=true;}
 if(mode==10){riderData.idleAnim=nullptr;horseData.idleAnim=nullptr;r.actionClearFrames=1;r.pendingAction=kRear;r.pendingGrounded=true;}
 answer=false;events.clear();
}
void Run(){auto&r=Selected();switch(route){
 case 0:answer=BeginHitRider(r,&rider,&horse,0);break;
 case 1:case 2:case 12:answer=BeginDeathRider(r,&rider,&horse,false);break;
 case 3:answer=UpdateHitRider(r,&rider,&horse,.1f);break;
 case 4:answer=UpdateActionStop(r,&rider,&horse,BodyAnimData(r,&rider),HorseAnimData(&horse),.1f);break;
 case 5:answer=ReleaseJumpForFall(&rider,&horse);break;
 case 6:case 7:case 10:Update(&rider,&horse,signals,.1f);break;
 case 8:case 9:case 11:AiUpdate(0,&rider,&horse,signals,.1f);break;
 default:std::abort();}}
bool Same(){if(!captured||std::memcmp(&s_player,&sentinels[0],sizeof(Rider)))return false;for(unsigned i=0;i<kMaxAiSessions;++i)if(std::memcmp(&s_ai[i],&sentinels[i+1],sizeof(Rider)))return false;return !std::memcmp(rootMotion,rootSentinels,sizeof rootMotion);}
void Check(bool okay,const char*name){++checks;if(!okay){++failures;printf("FAIL %s route=%u mutation=%u event=%u\n",name,route,mutation,eventAt);}}
void Dump(){auto&r=Selected();printf("state %u %d active%d action%u hit%d death%d clip%u current%u retry%.2f idle%.2f hitElapsed%.2f\n",route,answer,r.active,r.action.id==kActionCount?0xFFFFFFFFu:unsigned(r.action.id),r.hitActive,r.deathActive,unsigned(r.currentClip),r.current?(unsigned)r.current->refID:0,r.actionStopRetry,r.idleSeconds,r.hitElapsed);for(auto&e:events)printf("  %s\n",e.c_str());}
void Valid(){for(unsigned r=0;r<13;++r)for(unsigned mode=0;mode<11;++mode){Setup(r,mode);Run();Dump();}puts("valid controls pass");}
void Reentry(){for(bool refuse:{false,true})for(unsigned r=0;r<13;++r)for(unsigned edge=1;edge<=2;++edge)for(unsigned m=1;m<=18;++m){Setup(r);veto=refuse;mutation=m;eventAt=edge;Run();Check(Same(),"replacement pair untouched");Check(eventCount==edge&&events.size()==postEventIndex,"no post-event work");}
 for(unsigned which:{19u,20u})for(unsigned r=0;r<13;++r){Setup(r);mutation=which;allocated=new AnimData(which==19?riderData:horseData);if(which==19)riderProcess.data=allocated;else horseProcess.data=allocated;Run();Check(freed&&Same()&&events.size()==postEventIndex,"freed pair data");}
 for(unsigned r:{3u,4u,5u})for(unsigned m:{10u,11u,14u,15u}){Setup(r);rider.animData1stPerson=&riderData;mutation=m;Run();Check(Same()&&events.size()==postEventIndex,"null getter actor protected");}
 printf("HorsePairedStopContinuation %u checks, %u failures\n",checks,failures);}
int main(int argc,char**argv){assert(argc==2);if(!strcmp(argv[1],"valid"))Valid();else if(!strcmp(argv[1],"reentry"))Reentry();else if(!strcmp(argv[1],"getters")){Setup(5);traceGetters=true;Run();for(char c:getterOrder)putchar(c);putchar('\n');}else if(!strcmp(argv[1],"baseline-red")){Setup(4);mutation=18;Run();Check(Same(),"old action retry clobbers replacement");printf("baseline checks=%u failures=%u\n",checks,failures);}else if(!strcmp(argv[1],"uaf")){Setup(0);mutation=20;allocated=new AnimData(horseData);horseProcess.data=allocated;Run();Check(Same(),"freed horse data");}else std::abort();return failures?1:0;}
'''

def make(old):
    source=read('drivables/HorseMount.cpp',old);core=read('Drivables.cpp',old)
    output=COMMON.replace('SDK_STOP',block((ROOT/'nvse/GameProcess.h').read_text(),'__forceinline void StopIdle()')).replace('SDK_PLAY',block((ROOT/'nvse/GameProcess.h').read_text(),'__forceinline void PlayIdle('))
    tokens=['RideContinuation::Token RideContinuation::Capture(','bool RideContinuation::Current(']
    if not old:tokens+=['RideContinuation::PlayerToken RideContinuation::CapturePlayer(','bool RideContinuation::CurrentPlayer(']
    output=output.replace('TOKEN','\n'.join(block(core,x) for x in tokens))
    types=['enum Clip :','enum Action :','enum DeathClip :','enum HitClip :','enum TetherClip :','struct Entry\n','struct ActionEntry\n','struct DeathEntry\n','struct HitEntry\n','struct MountedPat\n','struct Rider\n','static const Entry kEntries[kClipCount]','static const ActionEntry kActions[','static const HitEntry kHitEntries[','static const DeathEntry kDeathEntries[']
    output=output.replace('TYPES','\n'.join(block(source,x)+';' for x in types))
    symbols=['static AnimData* StableActorAnimData(','static bool StableAiPair(','static AnimData* BodyAnimData(','static AnimData* HorseAnimData(','static bool IsOurs(','static bool IsHorseAction(','static void ForgetHorseSlope(','static void ForgetVisual(','static void ClearCurrentActionState(','static void ResetActionState(','static bool FormOwned(','static void ClearHitState(','static bool SetDeathHold(','static bool CanRequest(','static bool HitAvailable(','static bool DeathAvailable(','static UInt8 SelectDeathClip(','static bool IsJumpAction(','static bool IsRearAction(','static UInt8 RearActionForSide(','static UInt8 JumpActionForGroup(','static UInt8 ClipForGroup(']
    helpers='\n'.join(block(source,x) for x in symbols)
    if not old:
        helpers+='\n'+'\n'.join(re.search(x,source)[0] for x in [r'constexpr float kReloadSeatReleaseMax = [^;]+;',r'static UInt32 s_reloadSeatLogFrame = [^;]+;'])
        helpers+='\n'+'\n'.join(block(source,x) for x in ['static bool IsBoardingClip(', 'static bool NativeReloadAction(','static void EndReloadHold(','static float AdvanceSeatTime('])
    helpers+='\n'+block(source,'struct PairContinuation')+';\n'+block(source,'static PairContinuation CapturePair(AnimData*')
    if not old:helpers+='\n'+block(source,'static PairContinuation CapturePair(Actor*')
    if not old:
        helpers+='\n'+'\n'.join(block(source,x) for x in ['bool IsSeatLoop(','static HorseRearJump::Window RearJumpWindow(','static float OwnedPhase(','static bool RearJumpSupported(','static bool EmptyIdleSlots('])
    helpers+='\n'+'\n'.join(block(source,x) for x in ['static bool StopActionForms(','static bool StopHitForms(','static void RequestHitPair(','static void RequestDeathPair(',('static void RequestActionPair(' if old else 'static bool RequestActionPair('),'static void BeginActionStop(','static bool StartAction(','static bool BeginHitRider(','static bool BeginDeathRider(','static bool UpdateHitRider(','static bool UpdateActionStop(','static bool UpdateAction('])
    deactivate=block(source,'static void DeactivateRiderSequences(');assert deactivate.count('0x4EFDC0')==1
    helpers+='\n'+deactivate.replace('0x4EFDC0','(uintptr_t)&NativeDeactivate')
    helpers+='\n'+'\n'.join(block(source,x) for x in ['static bool EndRider(Rider& r, Actor* rider)\n','static void UpdateRider(','static Rider* AiRider(','void Update(PlayerCharacter* pc,','void AiUpdate(unsigned index,','bool ReleaseJumpForFall('])
    queues = r"""
void Queues(){
 for(bool ai:{false,true})for(bool own:{false,true}){
  Setup(ai?9:7);auto&r=Selected();plays=0;
  ResetActionState(r);r.mountHold=r.swingHold=r.dismountHold=0;r.suspended=r.hitActive=r.deathActive=false;
  r.current=&seat;r.currentClip=kIdle;r.requests=1;r.retry=.25f;r.seenActive=r.poseEverActive=false;
  riderData.idleAnim=nullptr;riderData.queuedIdleAnim=&queuedRider;queuedRider.idleForm=own?&seat:&foreign;
  for(unsigned frame=0;frame<60;++frame)UpdateRider(r,&rider,&horse,signals,.016f);
  assert(!plays&&r.requests==1&&riderData.queuedIdleAnim==&queuedRider);
  riderData.queuedIdleAnim=nullptr;
  for(unsigned frame=0;frame<20;++frame)UpdateRider(r,&rider,&horse,signals,.016f);
  assert(plays==1&&r.requests==2);
 }
 for(bool riderFirst:{false,true}){
  Setup(0);auto&r=Selected();plays=0;
  auto& lag=riderFirst?horseData:riderData;
  auto* pending=riderFirst?&queuedHorse:&queuedRider;
  lag.idleAnim=nullptr;lag.queuedIdleAnim=pending;
  for(unsigned frame=0;frame<60;++frame)assert(!RequestActionPair(r,&riderData,&horseData,kJumpCanter));
  assert(!plays&&lag.queuedIdleAnim==pending);
  pending->idleForm=riderFirst?&actionHorse:&actionRider;
  assert(!RequestActionPair(r,&riderData,&horseData,kJumpCanter)&&!plays);
  lag.queuedIdleAnim=nullptr;
  assert(RequestActionPair(r,&riderData,&horseData,kJumpCanter)&&plays==1);
 }
 for(bool hit:{false,true}){
  Setup(0);auto&r=Selected();plays=0;replaceRoot=true;
  r.hitActive=r.deathActive=true;r.hitClip=r.deathClip=0;
  if(hit)RequestHitPair(r,&riderData,&horseData,0);else RequestDeathPair(r,&riderData,&horseData,0);
  assert(plays==1);replaceRoot=false;
 }
}
"""
    main = MAIN if old else MAIN.replace('int main(',queues+'int main(').replace('assert(argc==2);','assert(argc==2);if(!strcmp(argv[1],"queues")){Queues();return 0;}')
    return output.replace('HELPERS',helpers)+DRIVER+main

def win(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
def build(cpp,exe,flags):
    if not args.native:
        subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True);return
    bat=exe.with_suffix('.bat');command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+win(ROOT),win(cpp),'/Fe:'+win(exe)])
    bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n')
    subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=WORK,check=True)
for old in [True,False]:(WORK/('baseline.cpp' if old else 'candidate.cpp')).write_text(make(old))
modes=[('win32',['/O2','/fp:precise']),('win32_rtc',['/Od','/RTC1'])] if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]
for name,flags in modes:
    exes=[]
    for label in ['baseline','candidate']:
        exe=WORK/(label+'_'+name+('.exe' if args.native else ''));build(WORK/(label+'.cpp'),exe,flags);exes.append(exe)
    subprocess.run([str(exes[1]),"queues"],check=True)
    valid=[subprocess.check_output([str(exe),'valid'],text=True) for exe in exes]
    assert valid[0]==valid[1],''.join(difflib.unified_diff(valid[0].splitlines(True),valid[1].splitlines(True)))
    (WORK/(name+'_valid.txt')).write_text(valid[1])
    getters=[subprocess.check_output([str(exe),'getters'],text=True) for exe in exes]
    (WORK/(name+'_getters.txt')).write_text('baseline '+getters[0]+'candidate '+getters[1])
    assert getters[0][:2]==getters[1][:2],getters
    red=subprocess.run([str(exes[0]),'baseline-red'],capture_output=True,text=True);assert red.returncode==1,red.stdout+red.stderr;(WORK/(name+'_baseline_red.txt')).write_text(red.stdout+red.stderr)
    green=subprocess.run([str(exes[1]),'reentry'],capture_output=True,text=True);assert green.returncode==0,green.stdout+green.stderr;(WORK/(name+'_candidate.txt')).write_text(green.stdout+green.stderr)
    if name=='sanitized':
        red=subprocess.run([str(exes[0]),'uaf'],capture_output=True,text=True);assert red.returncode and 'heap-use-after-free' in red.stderr,red.stdout+red.stderr;(WORK/'baseline_uaf.txt').write_text(red.stdout+red.stderr)
    print(name,'matched',len(valid[1].splitlines()),'valid trace records;',green.stdout.strip())
