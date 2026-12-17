"""Exercise the production stationary-turn input and rendered-completion gates."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
ROOT=Path(__file__).resolve().parents[1]
s=(ROOT/'drivables/HorseMount.cpp').read_text()
a=s.index('\t\tfloat pivot = std::isfinite(signals.pivot)');b=s.index('\n\t\tbool action = UpdateAction(',a)
routing=s[a:b]
a=s.index('\tstatic bool UpdateActionStop');b=s.index('\n\tstatic bool UpdateAction(',a)
completion=s[a:b]
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include "drivables/LivingMount.h"
#include "drivables/HorseAction.h"
#include "drivables/HorseRearJump.h"
#include "drivables/HorseRearJumpAssets.h"
using UInt8=unsigned char;
using UInt32=unsigned;
struct Actor {};struct TESObjectREFR {};struct TESIdleForm {};
struct Idle {TESIdleForm* idleForm;};
struct AnimData {bool active=false;Idle*idleAnim=nullptr,*queuedIdleAnim=nullptr;};
constexpr unsigned kPivotLeft=6,kPivotRight=7,kRearJumpReady=8,kRearJump=9,kActionCount=10;
constexpr unsigned kNoClip=~0u,kIdle=0;
namespace IdleQueue {constexpr float kPatience=2.5f;}
struct Rider {struct {void Bind(AnimData*){} struct{Idle*record;TESIdleForm*form;}queued;}gait;HorseAction::State action;bool player=false,actionStopping=false,pendingGrounded=false,seenActive=false,carryPending=false,carryVerify=false;unsigned pendingAction=kActionCount,actionClearFrames=0,currentClip=0,requests=0,actionSerial=0;float pivotRate=0,actionStopElapsed=0,actionStopRetry=0,retry=0;void*current=nullptr;const char*tag="test",*actionStopReason=nullptr;};
struct Signals {float pivot=0;bool locomotionRequested=false,soloBusy=false,grounded=true,airborne=false,canRear=true,controllerValid=true;};
unsigned starts=0,stops=0;
void BeginActionStop(Rider&r,const char*){r.actionStopping=true;++stops;}
bool StartAction(Rider&r,void*,void*,UInt8 action,bool ground){HorseAction::Spec spec{10,0,1,true,true,true,false,0,true};if(!HorseAction::CanStart(r.action,action,spec,ground))return false;r.action.id=action;r.action.priority=10;r.action.interruptible=true;++starts;return true;}
namespace HorsePivotNative {bool Active(AnimData* state,bool){return state&&state->active;}}
TESIdleForm* s_actionRiderForms[kActionCount]={},*s_actionHorseForms[kActionCount]={};
TESIdleForm seatForm,pivotForm;TESIdleForm*s_forms[]={&seatForm};Idle seated{&seatForm},turning{&pivotForm};unsigned returns=0;
struct {const char* name="pivot";} kActions[kActionCount];
bool current=true;Rider*replaceAction=nullptr;
struct Continuation {bool Current(){return current;}};
Continuation CapturePair(Actor*,TESObjectREFR*,AnimData*,AnimData*){return {};}
bool FormOwned(AnimData*d,TESIdleForm*f){return d&&f&&((d->idleAnim&&d->idleAnim->idleForm==f)||(d->queuedIdleAnim&&d->queuedIdleAnim->idleForm==f));}
bool StopActionForms(AnimData*r,AnimData*h,unsigned,TESIdleForm*to=nullptr){if(to){r->idleAnim=nullptr;r->queuedIdleAnim=&seated;++returns;}h->idleAnim=nullptr;if(replaceAction){replaceAction->action.id=3;replaceAction->actionStopping=false;}return true;}
void ClearCurrentActionState(Rider&r){r.action={};r.actionStopping=false;r.actionClearFrames=0;}
void ResetActionState(Rider&r){ClearCurrentActionState(r);}
bool RearJumpSupported(const Rider&,TESObjectREFR*){return false;}
bool EmptyIdleSlots(AnimData*data){return data&&!data->idleAnim&&!data->queuedIdleAnim;}
HorseRearJump::Window RearJumpWindow(){return {HorseRearJumpAssets::windowBegin,HorseRearJumpAssets::windowEnd,HorseRearJumpAssets::maximumPhaseDifference,HorseRearJumpAssets::maximumReleaseDelay};}
void Log(const char*,...){}
void Route(Rider&r,const Signals&signals){void*rider=nullptr,*horse=nullptr;Continuation continuation;ROUTING}
COMPLETION
bool Waiting(Rider&r,bool horse,bool body){AnimData h{horse},b{body,&seated};return UpdateActionStop(r,nullptr,nullptr,&b,&h,.016f);}
int main(){
 // small NPC corrections cannot start or requeue a pivot, including while the previous pair fades
 for(float side:{-1.f,1.f}) {
  Rider npc;Signals input;
  unsigned before=starts;
  for(float value:{.049f,.051f,.06f,.09f,.05f,.04f}) {
   input.pivot=side*value;Route(npc,input);assert(starts==before&&!HorseAction::Active(npc.action));
  }
  input.pivot=side*.3f;Route(npc,input);assert(starts==before+1);
  unsigned turn=npc.action.id;
  for(float value:{.09f,.06f,.051f,.08f}) {
   input.pivot=side*value;Route(npc,input);
   assert(npc.action.id==turn&&!npc.actionStopping&&starts==before+1);
  }
  input.pivot=side*.04f;Route(npc,input);assert(npc.actionStopping);
  for(float value:{.051f,.09f,-.06f,.04f}) {
   input.pivot=side*value;Route(npc,input);assert(npc.pendingAction==kActionCount);
   assert(Waiting(npc,true,false));assert(starts==before+1);
  }
  assert(Waiting(npc,false,false));assert(!Waiting(npc,false,false));
  assert(!HorseAction::Active(npc.action)&&starts==before+1);
 }
 // an opposite correction must also earn a new turn, rather than borrowing the previous turn's lower threshold
 for(float side:{-1.f,1.f}) {
  Rider npc;Signals input;input.pivot=side*.3f;Route(npc,input);
  input.pivot=-side*.06f;Route(npc,input);assert(npc.actionStopping&&npc.pendingAction==kActionCount);
  input.pivot=-side*.3f;Route(npc,input);
  unsigned wanted=side<0?kPivotRight:kPivotLeft;
  assert(npc.pendingAction==wanted);
  assert(Waiting(npc,true,true));assert(Waiting(npc,false,true));assert(Waiting(npc,false,false));
  assert(Waiting(npc,false,false)&&npc.action.id==wanted);
 }
 // the player's existing low-speed steering and fade reversal remain responsive
 for(float side:{-1.f,1.f}) {
  Rider player;player.player=true;Signals input;unsigned before=starts;
  input.pivot=side*.06f;Route(player,input);assert(starts==before+1);
  input.pivot=side*.04f;Route(player,input);assert(player.actionStopping);
  input.pivot=-side*.06f;Route(player,input);
  assert(player.pendingAction==(side<0?kPivotRight:kPivotLeft));
 }
 // replay the yaw reducer with corrections around the old threshold at several frame rates
 const LivingMount::Params params{708.75f,91.875f,156.1875f,75,216.7685f,140,
  708.75f,620,336,260,84.375f,.8f,.5f,.65f,507.2f,420};
 for(float dt:{1.f/30,1.f/75,1.f/144}) {
  Rider npc;LivingMount::State motion{};unsigned before=starts;
  for(float seconds=0;seconds<10;seconds+=dt) {
   LivingMount::Input reins{0,0,1,.05f+.025f*std::sin(seconds*30),false,false};
   auto frame=LivingMount::Step(motion,params,reins,91.875f,dt);
   Signals input;input.pivot=frame.pivot;Route(npc,input);
   assert(starts==before&&!HorseAction::Active(npc.action));
  }
 }
 // cancellation gates still override a sustained NPC turn
 for(unsigned gate=0;gate<6;++gate) {
  Rider npc;Signals input;input.pivot=.3f;Route(npc,input);
  switch(gate) {
   case 0:input.controllerValid=false;break;
   case 1:input.locomotionRequested=true;break;
   case 2:input.soloBusy=true;break;
   case 3:input.grounded=false;break;
   case 4:input.airborne=true;break;
   case 5:input.pivot=std::numeric_limits<float>::quiet_NaN();break;
  }
  Route(npc,input);assert(npc.actionStopping&&npc.pendingAction==kActionCount);
 }
 starts=stops=0;
 Rider r;Signals s;s.pivot=-1;Route(r,s);assert(r.action.id==kPivotLeft&&starts==1);
 s.pivot=1;Route(r,s);assert(r.actionStopping&&r.pendingAction==kPivotRight&&stops==1&&starts==1);
 s.pivot=-1;Route(r,s);assert(r.pendingAction==kPivotLeft&&starts==1);
 s.pivot=0;Route(r,s);assert(r.pendingAction==kActionCount);
 s.pivot=1;s.locomotionRequested=true;Route(r,s);assert(r.pendingAction==kActionCount);
 s.locomotionRequested=false;Route(r,s);assert(r.pendingAction==kPivotRight);
 assert(Waiting(r,true,false)&&r.actionClearFrames==0);
 assert(Waiting(r,false,true)&&r.actionClearFrames==0);
 assert(Waiting(r,false,false)&&r.actionClearFrames==1);
 assert(Waiting(r,false,false));assert(r.action.id==kPivotRight&&starts==2);
 r.pendingAction=3;s.pivot=0;Route(r,s);assert(r.pendingAction==3);
 Rider idle;s.pivot=1;s.locomotionRequested=true;Route(idle,s);assert(!HorseAction::Active(idle.action));
 s.locomotionRequested=false;s.controllerValid=false;Route(idle,s);assert(!HorseAction::Active(idle.action));
 {
  Rider p;p.action.id=kPivotLeft;p.actionStopping=true;p.currentClip=kNoClip;
  s_actionRiderForms[kPivotLeft]=s_actionHorseForms[kPivotLeft]=&pivotForm;
  AnimData rider{true,&turning},horse{true,&turning};
  assert(UpdateActionStop(p,nullptr,nullptr,&rider,&horse,.016f));
  assert(returns==1&&p.current==&seatForm&&p.currentClip==kIdle&&p.requests==1);
  assert(UpdateActionStop(p,nullptr,nullptr,&rider,&horse,.016f));assert(returns==1);
  rider.active=false;assert(UpdateActionStop(p,nullptr,nullptr,&rider,&horse,.016f));
  horse.active=false;assert(UpdateActionStop(p,nullptr,nullptr,&rider,&horse,.016f));
  assert(!UpdateActionStop(p,nullptr,nullptr,&rider,&horse,.016f));
  assert(!HorseAction::Active(p.action)&&p.current==&seatForm&&p.currentClip==kIdle&&returns==1);
 }
 {
  Rider p;p.action.id=kPivotLeft;p.actionStopping=true;p.pendingAction=3;
  AnimData rider{true,&turning},horse{true,&turning};unsigned before=returns;
  assert(UpdateActionStop(p,nullptr,nullptr,&rider,&horse,.016f));
  assert(returns==before&&p.current==nullptr&&p.requests==0);
 }
 for(bool replace:{false,true}){
  Rider p;p.action.id=kPivotLeft;p.actionStopping=true;
  AnimData rider{true,&turning},horse{true,&turning};
  current=replace;replaceAction=replace?&p:nullptr;
  assert(!UpdateActionStop(p,nullptr,nullptr,&rider,&horse,.016f));
  assert(p.current==nullptr&&p.requests==0);
  if(replace)assert(p.action.id==3&&!p.actionStopping);
 }
 puts("pivot routing: NPC steering hysteresis, fade noise, reversal, player controls, yaw replay, cancellation gates, action preservation and both rendered tails passed");
}
'''.replace('ROUTING',routing).replace('COMPLETION',completion)
with TemporaryDirectory() as folder:
 source=Path(folder)/'routing.cpp';source.write_text(fixture)
 for mode,flags in [('release',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer'])]:
  exe=Path(folder)/mode
  subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(source),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
