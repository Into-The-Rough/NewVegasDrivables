"""Reproduce publication after a synchronous mount animation callback ends the ride."""
from pathlib import Path
import argparse
import subprocess
ROOT=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--source',type=Path);p.add_argument('--deep',action='store_true');p.add_argument('--profile-reload',action='store_true');p.add_argument('--native',action='store_true');p.add_argument('--expect-failures',action='store_true');args=p.parse_args()
if args.profile_reload:args.deep=True
WORK=ROOT/'build/core_to_5000/living_mount_lifetime'/('native' if args.native else 'host');WORK.mkdir(parents=True,exist_ok=True)
source=(args.source or ROOT/'drivables/MountAnimation.cpp').read_text();core=(ROOT/'Drivables.cpp').read_text()
def function(text,marker):
 a=text.index(marker);b=text.index('{',a);d=1;e=b
 while d:e+=1;d+=(text[e]=='{')-(text[e]=='}')
 return text[a:e+1]
actual='\n'.join(function(source,m) for m in ['Frame Player(','Frame Ai('])
token='\n'.join(function(core,m) for m in ['RideContinuation::Token RideContinuation::Capture(','bool RideContinuation::Current('])
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>
#ifdef _MSC_VER
#include <Windows.h>
#include "internal/base_defs.h"
static_assert(sizeof(UInt32)==4);
#endif
#include "drivables/Config.h"
#include "drivables/LivingMount.h"
#include "drivables/RideContinuation.h"
#include "drivables/MountAnimation.h"
struct NiVector3;
#include "drivables/HorseMount.h"
struct NiControllerSequence {enum{kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut};};
struct BSAnimGroupSequence:NiControllerSequence {
 unsigned state=kState_Animating;float beginKeyTime=0,endKeyTime=1,lastScaledTime=0,lastTime=0,frequency=1,offset=0;
 const char* sequenceName="test";
};
struct AnimData {enum{kSequence_Movement=1};BSAnimGroupSequence* animSequence[8]={};unsigned animGroupIDs[8]={};};
class BaseProcess {public:AnimData* animation=nullptr;AnimData* GetAnimData(){return animation;}};
struct TESForm {UInt32 refID=0;};
class TESObjectREFR:public TESForm {};
class Actor:public TESObjectREFR {public:BaseProcess* baseProcess=nullptr;};
class PlayerCharacter:public Actor {public:AnimData* animData1stPerson=nullptr;static PlayerCharacter* GetSingleton(){return nullptr;}};
Actor horse,replacement;AnimData animation,newAnimation;BaseProcess process,newProcess;BSAnimGroupSequence sequence;
bool mutated=false,nativeAccepts=true;unsigned nativeCalls=0,staleReads=0,frequencyWrites=0,seedWrites=0,mutation=0;
namespace Drivables {
struct Bank {bool driving=true,driveActive=true;UInt32 vehicle=77;MountAnimation::State animation;UInt8 currentGroup=255;}bank,other;
Bank* s_cur=&bank;unsigned s_cycleAPGeneration=0;
#define s_vehRefID (s_cur->vehicle)
#define s_driving (s_cur->driving)
#define s_driveActive (s_cur->driveActive)
std::map<UInt32,TESForm*> forms;
TESForm* LookupForm(UInt32 id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
TESObjectREFR* ResolveVehicleRef(UInt32 id){return static_cast<TESObjectREFR*>(LookupForm(id));}
UInt8* GetVehicleAnimData(Actor* a){if(mutated)++staleReads;return reinterpret_cast<UInt8*>(a->baseProcess?a->baseProcess->GetAnimData():nullptr);}
void SetSequenceFrequency(BSAnimGroupSequence* s,float f){if(s){if(mutated)++frequencyWrites;s->frequency=f;}}
void Log(const char*,...){}
//this fixture exercises ordinary publication with the optional layer disabled
UInt32 PresentedGroup(Actor*,UInt32 group){return group;}
bool IsMountWalkEndClip(UInt8 c){return c==HorseMount::kSoloWalkEndLeft||c==HorseMount::kSoloWalkEndRight;}
}
namespace HorseAnimClock {void SeedPhase(BSAnimGroupSequence* s,float p,float c){if(mutated)++seedWrites;s->lastScaledTime=p;s->offset=-c;}}
namespace Drivables {
'''+token+r'''
void Interrupt(){
 if(!mutation)return;
 mutated=true;
 switch(mutation){
 case 1:++s_cycleAPGeneration;bank.animation={};bank.currentGroup=201;break;
 case 2:s_cur=&other;break;
 case 3:bank.driving=false;break;
 case 4:bank.driveActive=false;break;
 case 5:bank.vehicle=78;break;
 case 6:forms.erase(77);break;
 case 7:forms[77]=&replacement;break;
 case 8:horse.baseProcess=&newProcess;break;
 case 9:process.animation=&newAnimation;break;
 }
}
bool MountAnimation::Present(State& state,Actor*,UInt32 group){
 ++nativeCalls;
 if(nativeAccepts){animation.animSequence[1]=&sequence;animation.animGroupIDs[1]=unsigned(group);state.livingMountCarryPending=true;state.livingMountCarryPhase=.37f;state.livingMountCarryClock=3;}
 Interrupt();return nativeAccepts;
}
}
namespace Drivables::MountAnimation {
'''+actual+r'''
}
using namespace Drivables;
int main(){
 unsigned failures=0,cases=0;
 for(unsigned method=0;method<2;++method)for(unsigned refusal=0;refusal<2;++refusal)for(unsigned event=0;event<10;++event){
  bank={};other={};s_cur=&bank;s_cycleAPGeneration=0;forms.clear();horse.refID=replacement.refID=77;
  horse.baseProcess=&process;process.animation=&animation;newProcess.animation=&newAnimation;
  animation={};newAnimation={};sequence={};forms[77]=&horse;mutation=event;nativeAccepts=!refusal;
  mutated=false;nativeCalls=staleReads=frequencyWrites=seedWrites=0;
  MountAnimation::Presentation input{255,0,false,false,100,"none",0};
  MountAnimation::Frame desired{LivingMount::kForwardGroup,1.3f};
  auto frame=method?MountAnimation::Ai(bank.animation,&horse,bank.currentGroup,desired,.016f):MountAnimation::Player(bank.animation,&horse,bank.currentGroup,desired,input,120,.016f);
  assert(nativeCalls==1);++cases;
  if(!event){assert(frame.group==desired.group&&frame.frequency==desired.frequency);assert(bank.currentGroup==(nativeAccepts?desired.group:255));continue;}
  bool failed=staleReads||frequencyWrites||seedWrites;
  if(event==1)failed|=bank.currentGroup!=201||bank.animation.livingMountCarryPending||bank.animation.livingMountDeferredGroup!=255||bank.animation.livingMountDeferredSeconds!=0;
  else failed|=bank.currentGroup!=255;
  if(failed){++failures;printf("invalid continuation method=%u refusal=%u mutation=%u reads=%u frequency=%u seed=%u group=%u\n",method,refusal,event,staleReads,frequencyWrites,seedWrites,bank.currentGroup);}
 }
 printf("living mount animation: %u cases, %u invalid continuations\n",cases,failures);
 return EXPECT_FAILURES ? (failures?0:1) : (failures?1:0);
}
'''
if args.deep:
    fixture=fixture.replace('struct NiControllerSequence {enum{', 'struct NiControllerSequence {enum{kCycle_Loop=0};enum{')
    fixture=fixture.replace('unsigned state=kState_Animating;', 'unsigned state=kState_Animating,cycleType=kCycle_Loop;')
    fixture=fixture.replace('unsigned animGroupIDs[8]={};};', 'unsigned animGroupIDs[8]={};float timePassed=0;};')
    fixture=fixture.replace('BaseProcess* baseProcess=nullptr;', 'BaseProcess* baseProcess=nullptr;TESForm* baseForm=nullptr;void SetAltered(bool);')
    fixture=fixture.replace('unsigned nativeCalls=0,', 'unsigned lateNative=0,nativeCalls=0,')
    fixture=fixture.replace('BSAnimGroupSequence sequence;', 'BSAnimGroupSequence sequence,beforeSequence;TESForm base;')
    fixture=fixture.replace('nativeCalls=staleReads=frequencyWrites=seedWrites=0;', 'lateNative=nativeCalls=staleReads=frequencyWrites=seedWrites=0;')
    fixture=fixture.replace('sequence={};forms[77]=&horse;', 'sequence={};beforeSequence={};beforeSequence.lastScaledTime=.3f;animation.animSequence[1]=&beforeSequence;animation.animGroupIDs[1]=LivingMount::kForwardGroup;horse.baseForm=&base;forms[77]=&horse;')
    fixture=fixture.replace('bool failed=staleReads||frequencyWrites||seedWrites;', 'bool failed=staleReads||frequencyWrites||seedWrites||lateNative;')
    old_present=function(fixture,'bool MountAnimation::Present(')
    fixture=fixture.replace(old_present,r'''struct BGSSaveLoadGame {static void* GetSingleton(){return nullptr;}};
void ThisCall(UInt32 address,void*,Actor*,UInt32 flags,int zero){assert(address==0x84A690&&flags==0x10000000&&!zero);if(mutated)++lateNative;}
Config profile;
Config* ProfileForForm(UInt32){profile.livingMount=profile.creatureAnims=profile.mountRiderPhaseCarry=true;return &profile;}
#ifdef _MSC_VER
UInt16 __fastcall Variant(Actor*,void*,UInt32 group,UInt32 a,UInt32 b,AnimData*)
#else
#define __thiscall
UInt16 Variant(Actor*,UInt32 group,UInt32 a,UInt32 b,AnimData*)
#endif
{assert(!a&&!b);return UInt16(group);}
#ifdef _MSC_VER
void* __fastcall PlayGroup(AnimData*,void*,UInt32 group,UInt32 mode,UInt32 a,UInt32 b)
#else
void* PlayGroup(AnimData*,UInt32 group,UInt32 mode,UInt32 a,UInt32 b)
#endif
{assert(mode==1&&a==UInt32(-1)&&b==UInt32(-1));++nativeCalls;if(nativeAccepts){animation.animSequence[1]=&sequence;animation.animGroupIDs[1]=unsigned(group);}Interrupt();return nativeAccepts?&sequence:nullptr;}
#ifdef _MSC_VER
void __fastcall QueueAction(Actor*,void*,UInt32,void*)
#else
void QueueAction(Actor*,UInt32,void*)
#endif
{if(mutated)++lateNative;}
const std::uintptr_t kAddr_GetGroupIDVariant=(std::uintptr_t)&Variant,kAddr_AnimDataPlayGroup=(std::uintptr_t)&PlayGroup,kAddr_QueueAnimAction=(std::uintptr_t)&QueueAction;
constexpr UInt32 kAnimAction_Force_Script_Anim=0xE;
#ifndef _MSC_VER
constexpr int _TRUNCATE=-1;
template<size_t N>void strncpy_s(char(&out)[N],const char* in,int){std::strncpy(out,in,N-1);out[N-1]=0;}
#endif
namespace MountAnimation {
'''+function(source,'bool Play(')+r'''
}
bool MountAnimation::Present(State& state,Actor* actor,UInt32 group){return Play(state,actor,group);}
''')
    fixture=fixture.replace('using namespace Drivables;\nint main()', 'void Actor::SetAltered(bool){if(mutated)++lateNative;}\nusing namespace Drivables;\nint main()')
if args.profile_reload:
    fixture=fixture.replace('void Interrupt(){',r'''std::vector<Config> profiles;
unsigned profileReads=0;
void Interrupt(){
 if(mutation==10){
  std::vector<Config> replacementProfiles(2);
  replacementProfiles[0].livingMount=true;
  replacementProfiles[0].creatureAnims=true;
  replacementProfiles[0].mountRiderPhaseCarry=false;
  profiles.swap(replacementProfiles);
  return;
 }
 if(mutation==11){std::vector<Config>().swap(profiles);return;}
 if(mutation==12){profiles[0].mountRiderPhaseCarry=false;return;}
''')
    fixture=fixture.replace('Config profile;\nConfig* ProfileForForm(UInt32){profile.livingMount=profile.creatureAnims=profile.mountRiderPhaseCarry=true;return &profile;}',
        'Config* ProfileForForm(UInt32){++profileReads;return profiles.empty()?nullptr:&profiles[0];}')
    fixture=fixture.replace('for(unsigned event=0;event<10;++event)', 'for(unsigned event=10;event<13;++event)')
    fixture=fixture.replace('MountAnimation::Presentation input{',r'''profiles.clear();profiles.resize(1);
  profiles[0].livingMount=profiles[0].creatureAnims=profiles[0].mountRiderPhaseCarry=true;
  profileReads=0;
  auto unchangedRide=RideContinuation::Capture(&horse,&animation);
  MountAnimation::Presentation input{''')
    begin=fixture.index('  if(!event){')
    end=fixture.index('\n }\n printf(',begin)
    fixture=fixture[:begin]+r'''  assert(RideContinuation::Current(unchangedRide));
  assert(frame.group==desired.group&&frame.frequency==desired.frequency);
  assert(bank.currentGroup==(nativeAccepts?desired.group:255));
  bool failed=profileReads!=(nativeAccepts?2u:1u)||bank.animation.livingMountCarryPending||sequence.lastScaledTime!=0;
  if(failed){++failures;printf("stale profile method=%u refusal=%u mutation=%u reads=%u carry=%u phase=%g\n",method,refusal,event,profileReads,bank.animation.livingMountCarryPending,sequence.lastScaledTime);}
'''+fixture[end:]
    fixture=fixture.replace('living mount animation: %u cases, %u invalid continuations', 'living mount profile reload: %u cases, %u stale profile continuations')
fixture=fixture.replace('EXPECT_FAILURES' ,'true' if args.expect_failures else 'false');cpp=WORK/'animation.cpp';cpp.write_text(fixture)
for name,flags in ([] if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]):
 exe=WORK/name;subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
 if args.profile_reload and args.expect_failures and name=='sanitized':
  result=subprocess.run([str(exe)],text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT);print(result.stdout)
  assert result.returncode and 'AddressSanitizer: heap-use-after-free' in result.stdout
 else:subprocess.run([str(exe)],check=True)
if args.native:
 def win(p):return subprocess.check_output(['wslpath','-w',str(p)],text=True).strip()
 for name,flags in [('win32',['/O2','/fp:precise']),('win32_rtc',['/Od','/RTC1'])]:
  exe=WORK/(name+'.exe');bat=WORK/(name+'.bat');cmd=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+win(ROOT),win(cpp),'/Fe:'+win(exe)])
  bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+cmd+'\nexit /b %errorlevel%\n');subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=WORK,check=True);subprocess.run([str(exe)],check=True)
