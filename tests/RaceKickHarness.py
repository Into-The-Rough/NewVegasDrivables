"""Run the production race kick adapter against native animation/pick boundaries."""
from pathlib import Path
from TransitionFixtureSchema import legacy_transition_schema
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
source = legacy_transition_schema((root / "drivables/Racing.cpp").read_text())


def function(name, source=source):
    match = re.search(r"\b(?:static )?(?:void|bool|Actor\*)\s*" + name + r"\([^;{}]*\)\s*\{", source)
    assert match, name
    start = match.start()
    brace = source.index("{", start)
    depth = 1
    for end in range(brace + 1, len(source)):
        depth += (source[end] == "{") - (source[end] == "}")
        if not depth:
            return source[start:end + 1]
    raise AssertionError(name)


fixture = r'''
#include "dynamics/RaceStrike.h"
#include "dynamics/RaceCycle.h"
#include "dynamics/RaceMount.h"
#include "dynamics/CyclePolicy.h"
#include "drivables/RideControlsPolicy.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <functional>
using namespace RaceCore;
using UInt32=unsigned;
constexpr unsigned kEntrants=8;
enum Phase {Idle,Preparing,Countdown,Running,Results};
Phase s_phase=Running;
bool s_kickDown=false,s_kickRequested=false;
int s_kickSide=0;
float s_kickPoll=0,s_time=1,s_hudTime=0;
struct NiVector3 {float x=0,y=0,z=0;};
NiVector3 lookDirection={0,1,0};bool cameraAvailable=true;unsigned cameraCalls=0;
bool CameraAimRay(NiVector3& origin,NiVector3& direction){++cameraCalls;origin={};direction=lookDirection;return cameraAvailable;}
std::uint32_t s_rng=1;
bool s_aiDriving=false,inputAvailable=true,attackHeld=false;
struct {bool bicycle=true,motorcycle=false,boat=false,boostOn=true;unsigned keyForward=17,keyBack=31,keyLeft=30,keyRight=32,keyHandbrake=57,keyBoost=42;} s_cfg;
constexpr unsigned eCtrlID_Attack=4,kKeyState_Held=0;
unsigned inputReads=0;
bool consoleOpen=false;bool ConsoleIsOpen(){return consoleOpen;}
struct OSInputGlobals {
 unsigned char currKeyStates[256]{};
 static OSInputGlobals* GetSingleton(){static OSInputGlobals input;return inputAvailable?&input:nullptr;}
 bool GetControlState(unsigned control,unsigned state){assert(control==eCtrlID_Attack && state==kKeyState_Held);++inputReads;return attackHeld;}
};
namespace Racing {bool Active(){return s_phase==Preparing || s_phase==Countdown || s_phase==Running;}}

struct KickEffect {unsigned source=0,target=0;UInt32 sourceVehicle=0,targetVehicle=0,sourceActor=0,targetActor=0;bool knock=false;};
KickEffect s_kickEffects[8];unsigned s_kickEffectCount=0,s_kickGeneration=0;
unsigned damageCalls=0,knockCalls=0,readyCalls=0,playerVehicle=100,impactSounds=0,speechCalls=0;
constexpr unsigned kSpeechHit=0;
unsigned speechTarget=0;
std::function<void()> onSpeech;
void SpeakRaceTopic(unsigned target,unsigned topic){assert(target && target<kEntrants && topic==kSpeechHit && damageCalls && !s_kickEffectCount);++speechCalls;speechTarget=target;if(onSpeech)onSpeech();}
NiVector3 lastImpact;
namespace RaceAnnouncerCore { enum class Moment { Kick, Fence, Dynamite, Record }; }
namespace RaceAnnouncer { void Moment(RaceAnnouncerCore::Moment, unsigned) {} void Reset() {} void ReloadSettings(const char*) {} }
void PlayRandomFromFolder(const char* folder,float gain,const NiVector3* at){
 assert(!std::strcmp(folder,"Data\\Sound\\fx\\drivables\\bicycle\\kick_impact\\"));
 assert(gain==1 && at && !s_kickEffectCount);lastImpact=*at;++impactSounds;
}
std::function<void()> onDamage,onKnock,onAP;
float playerAP=100;unsigned apCalls=0;
float CycleActionPoints(){return playerAP;}
bool SpendCycleActionPoints(float cost){if(playerAP<cost)return false;playerAP-=cost;++apCalls;if(onAP)onAP();return true;}
bool knockSucceeds=true,readySucceeds=false,vehicleExists=true;
float vehicleHP=100;

struct Anim {bool active=true,available=true;int side=0;float time=0;};
struct TESObjectREFR {UInt32 refID=0;NiVector3 position;bool actor=false,loaded=true;bool IsActor(){return actor;}void* GetRefNiNode(){return loaded?this:nullptr;}};
struct Actor:TESObjectREFR {
 bool dead=false,ghost=false,knocked=false;void* baseProcess=this;float health=100;UInt32 lastAttacker=0;
 bool GetDead(){return dead;}bool GetIsGhost(){return ghost;}bool GetHasKnockedState(){return knocked;}
 void DamageHealthAndFatigue(float damage,float fatigue,Actor* source){
  assert(damage==RaceStrike::kDamage && !fatigue && source && !s_kickEffectCount);++damageCalls;
  lastAttacker=source->refID;health-=damage;if(health<=0)dead=true;if(onDamage)onDamage();
 }
};
struct PlayerCharacter:Actor {static PlayerCharacter* GetSingleton();};
PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
Actor drivers[8];TESObjectREFR vehicles[8],wall;
struct VehicleSessionState {
 struct{float speed=0;}planarMotion;
 bool driving=true,driveActive=true,airborne=false;unsigned mountPhase=0;
 struct {bool bicycle=true,motorcycle=false;}cfg;
 struct {unsigned refID=0;unsigned RefID()const{return refID;}}aiNpc;
 Anim cycleAnim;
};
VehicleSessionState s_playerSession,banks[8];VehicleSessionState*s_cur=&s_playerSession;
struct Racer {unsigned vehicle=0,driver=0;Car car;Progress progress;RaceStrike::State strike;RaceCycle::Energy energy;
 bool mounted=true,remote=false,returning=false,recover=false,knockedOff=false,positioned=true;
 float remountWait=0,remountUntil=0,pending=0,retry=0,offTrack=0;Driver brain;Point previous;char name[16]="rider";
};
Racer s_racers[8];unsigned s_entrants=2;
enum DriveInputSource {kInputNone,kInputKeyboard,kInputController,kInputMixed};
struct DriveActions {float throttle=0,reverse=0,brake=0,steer=0;bool boost=false;
 float handbrake=0,padRawThrottle=0,padRawBrake=0,padRawSteer=0,padThrottle=0,padBrake=0,padSteer=0;
 bool analogueSteer=false;DriveInputSource source=kInputNone;
};
struct XINPUT_GAMEPAD_EX {unsigned short wButtons=0;unsigned char bRightTrigger=0,bLeftTrigger=0;short sThumbLX=0,sThumbLY=0;} storedPad;
namespace MountInput {
 bool ControlState(unsigned control,unsigned state){auto input=OSInputGlobals::GetSingleton();return input&&input->GetControlState(control,state);}
 bool KeyHeld(unsigned key){auto input=OSInputGlobals::GetSingleton();return input&&input->currKeyStates[key]!=0;}
}
bool KeyHeld(UInt32 scancode);
namespace RideControls=Drivables::RideControls;
namespace Drivables::RideControls {
 Ride CurrentRide(){return Ride::Bicycle;}
 bool PadHeldAction(Action action){
  assert(action==Action::Handbrake || action==Action::Boost || action==Action::Kick);
  PadState pad;pad.buttons=storedPad.wButtons;pad.leftTrigger=storedPad.bLeftTrigger;pad.rightTrigger=storedPad.bRightTrigger;
  pad.leftX=storedPad.sThumbLX;pad.leftY=storedPad.sThumbLY;
  Layout layout=DefaultLayout(CurrentRide(),Mode::Riding);
  return layout.present[(unsigned)action] && PadHeld(pad,ResolvePad(layout.pad[(unsigned)action],nullptr));
 }
 bool KeyboardHeld(Action action){
  switch(action){
  case Action::MoveForward:return KeyHeld(s_cfg.keyForward);
  case Action::MoveBack:return KeyHeld(s_cfg.keyBack);
  case Action::MoveLeft:return KeyHeld(s_cfg.keyLeft);
  case Action::MoveRight:return KeyHeld(s_cfg.keyRight);
  case Action::Handbrake:return KeyHeld(s_cfg.keyHandbrake);
  case Action::Boost:return KeyHeld(s_cfg.keyBoost);
  default:assert(false);return false;
  }
 }
 bool Held(Action action){
  assert(action==Action::Kick);
  return MountInput::ControlState(eCtrlID_Attack,kKeyState_Held) || PadHeldAction(action);
 }
}
bool s_driving=false;float&s_speed=s_playerSession.planarMotion.speed;
TESObjectREFR* Ref(unsigned id){
 if(id==player.refID)return &player;
 for(unsigned i=0;i<8;++i){if(id==drivers[i].refID)return &drivers[i];if(id==vehicles[i].refID)return &vehicles[i];}
 return nullptr;
}
VehicleSessionState* SessionForVehicle(unsigned id){
 for(unsigned i=0;i<8;++i)if(vehicles[i].refID==id)return i?&banks[i]:&s_playerSession;
 return nullptr;
}
bool IsAiBank(VehicleSessionState* bank){return bank!=&s_playerSession;}
unsigned plays=0,rays=0;
namespace CycleAnim {
 bool Active(const Anim& anim){return anim.active;}
 bool Active(){return Active(s_playerSession.cycleAnim);}
 int KickSide(const Anim& anim){return anim.side;}
 int KickSide(){return KickSide(s_playerSession.cycleAnim);}
 bool StartKick(Anim& anim,Actor* actor,int side){assert(actor && actor->loaded);if(!anim.available||anim.side)return false;anim.side=side;anim.time=0;++plays;return true;}
 bool StartKick(PlayerCharacter* pc,int side){assert(pc==&player);return StartKick(s_playerSession.cycleAnim,pc,side);}
 bool KickContact(const Anim& anim,Actor*){return anim.side && anim.time>=CyclePolicy::kKickContactBegin && anim.time<=CyclePolicy::kKickContactEnd;}
 bool KickContact(PlayerCharacter*){return KickContact(s_playerSession.cycleAnim,&player);}
}
bool complete=true,rayHit=false;TESObjectREFR* owner=nullptr;
unsigned VehicleFilterInfo(TESObjectREFR* ref,unsigned layer){assert(ref && layer==37);return ref->refID;}
bool ProbeRay(float,float,float z,float,float,float ez,unsigned,float* fraction,void*,TESObjectREFR** out,void*,void*,void*,bool skip,bool* done){
 assert(z==90 && ez==90 && fraction && done && !skip);++rays;*out=owner;*done=complete;return rayHit;
}
template<class... A>void Log(const char*,A...){}
void CornerMessage(const char*){}
bool pushPending=false;bool PlayerPushPending(){return pushPending;}
unsigned GetPlayerVehicle(){return playerVehicle;}
bool ReadCar(Racer& r){r.car.p={float(r.vehicle),0,0};return vehicleExists;}
float VehicleHealth(unsigned){return vehicleHP;}
void Fail(Racer& r,const char*){r.progress.dnf=true;}
bool Ready(Racer& r,bool player,float){assert(!player && r.positioned && r.driver);++readyCalls;return readySucceeds;}
bool StopRideByVehicle(unsigned,bool){return true;}
bool KnockRider(unsigned vehicle,unsigned rider,unsigned source){
 assert(vehicle && rider && source);++knockCalls;
 auto* target=static_cast<Actor*>(Ref(rider));assert(target && target->health==90);
 bool authorized=false;for(auto& r:s_racers)if(r.vehicle==vehicle)authorized=r.knockedOff;
 assert(authorized);if(onKnock)onKnock();return knockSucceeds;
}

'''

tests = r'''
void fresh(){
 playerAP=100;apCalls=0;onAP={};impactSounds=0;lastImpact={};speechCalls=speechTarget=0;onSpeech={};
 s_phase=Running;s_kickDown=s_kickRequested=false;s_kickSide=0;s_kickPoll=0;s_time=1;s_entrants=2;
 s_playerSession={};plays=rays=cameraCalls=0;complete=true;rayHit=false;owner=nullptr;
 inputAvailable=true;*OSInputGlobals::GetSingleton()={};storedPad={};consoleOpen=false;s_driving=false;s_speed=0;
 s_aiDriving=false;inputAvailable=true;attackHeld=false;s_cfg={};inputReads=0;lookDirection={0,1,0};cameraAvailable=true;s_kickEffectCount=0;++s_kickGeneration;s_rng=1;damageCalls=knockCalls=readyCalls=0;onDamage={};onKnock={};
 pushPending=false;knockSucceeds=true;readySucceeds=false;vehicleExists=true;vehicleHP=100;playerVehicle=100;
 player.health=100;player.ghost=player.knocked=false;player.baseProcess=&player;
 player.refID=20;player.actor=true;player.loaded=true;player.dead=false;
 for(unsigned i=0;i<8;++i){
  s_racers[i]={};banks[i]={};drivers[i]={};vehicles[i]={};
  auto& r=s_racers[i];r.vehicle=vehicles[i].refID=100+i;
  drivers[i].refID=200+i;drivers[i].actor=true;r.driver=i?200+i:0;banks[i].aiNpc.refID=r.driver;
  r.car.cycle=true;r.car.present=true;r.car.speed=6;r.car.p={100.f*i,0,0};
 }
}
void request(float look=0,float steer=0){DriveActions a;a.steer=steer;lookDirection={look,1,0};RiderControls(100,a,true);UpdateKicks(.01f);}
void contact(unsigned i){(i?banks[i].cycleAnim:s_playerSession.cycleAnim).time=.6f;UpdateKicks(.01f);}
void unchangedControls(unsigned vehicle){
 for(DriveActions input:{DriveActions{1,0,0,.7f,true},DriveActions{0,0,0,-.4f,false},
  DriveActions{.5f,0,.85f,.2f,false},DriveActions{0,.7f,.2f,-.3f,false}}){
  auto output=input;RiderControls(vehicle,output,false);
  assert(output.throttle==input.throttle && output.reverse==input.reverse && output.brake==input.brake
   && output.steer==input.steer && output.boost==input.boost);
 }
}
void remountWindow(){
 for(float dt:{.02f,.1f})for(bool kicked:{false,true}){
  fresh();playerVehicle=0;auto& r=s_racers[0];r.knockedOff=kicked;
  r.progress.distance=500;r.progress.next=3;r.progress.laps=2;player.knocked=true;
  assert(UpdateKickRecovery(0,dt) && !r.progress.dnf && r.knockedOff && !r.mounted);
  float deadline=r.remountUntil;assert(fabs(deadline-s_time-25)<.001f);
  for(s_time+=dt;s_time<deadline-.001f;s_time+=dt){
   assert(UpdateKickRecovery(0,dt) && !r.progress.dnf && r.remountUntil==deadline);
   assert(r.progress.distance==500 && r.progress.next==3 && r.progress.laps==2 && r.previous.x==r.car.p.x);
  }
  s_time=deadline;assert(UpdateKickRecovery(0,dt) && r.progress.dnf);
 }
 fresh();playerVehicle=0;assert(UpdateKickRecovery(0,.1f) && !s_racers[0].progress.dnf);
 auto& r=s_racers[0];float deadline=r.remountUntil;s_time=deadline-.1f;
 playerVehicle=100;s_playerSession.mountPhase=1;
 assert(UpdateKickRecovery(0,.1f) && r.knockedOff && !r.progress.dnf);
 s_playerSession.mountPhase=0;
 assert(UpdateKickRecovery(0,.1f) && !r.knockedOff && r.mounted && !r.remountUntil && !r.progress.dnf);
 assert(!UpdateKickRecovery(0,.1f));
 playerVehicle=0;assert(UpdateKickRecovery(0,.1f) && r.remountUntil==s_time+25 && !r.progress.dnf);
 fresh();playerVehicle=0;assert(UpdateKickRecovery(0,.1f));
 s_time=s_racers[0].remountUntil+.01f;playerVehicle=100;
 assert(UpdateKickRecovery(0,.1f) && s_racers[0].progress.dnf);
 for(unsigned mode=0;mode<4;++mode){
  fresh();playerVehicle=0;
  if(mode==0)vehicleExists=false;if(mode==1)vehicleHP=0;if(mode==2)player.dead=true;
  if(mode==3)s_racers[0].car.cycle=false;
  assert(UpdateKickRecovery(0,.1f) && s_racers[0].progress.dnf);
 }
 puts("PASS bicycle crash/exit/kick remount deadline, repeat falls, frozen progress and car/wreck/death rules");
}
void kickInput(){
 for(int side:{-1,1}){
  fresh();s_cfg.keyLeft=70;s_cfg.keyRight=71;
  OSInputGlobals::GetSingleton()->currKeyStates[side<0?s_cfg.keyLeft:s_cfg.keyRight]=1;
  lookDirection={float(-side),1,0};auto actions=SampleDriveActions();auto before=actions;
  RiderControls(100,actions,true);UpdateKicks(.01f);
  assert(s_racers[0].strike.side==side && !cameraCalls && actions.steer==before.steer);
  assert(actions.throttle==before.throttle && actions.brake==before.brake && actions.boost==before.boost);
  lookDirection={float(side),1,0};actions.steer=-side;
  RiderControls(100,actions,true);UpdateKicks(.01f);assert(plays==1 && s_racers[0].strike.side==side);
  fresh();storedPad.sThumbLX=side<0?-20000:20000;lookDirection={float(-side),1,0};
  actions=SampleDriveActions();RiderControls(100,actions,true);UpdateKicks(.01f);
  assert(s_racers[0].strike.side==side && !cameraCalls);
  fresh();lookDirection={float(side),1,0};actions=SampleDriveActions();
  RiderControls(100,actions,true);UpdateKicks(.01f);assert(s_racers[0].strike.side==side && cameraCalls==1);
 }
 fresh();OSInputGlobals::GetSingleton()->currKeyStates[s_cfg.keyLeft]=1;
 OSInputGlobals::GetSingleton()->currKeyStates[s_cfg.keyRight]=1;lookDirection={-1,1,0};
 auto actions=SampleDriveActions();RiderControls(100,actions,true);UpdateKicks(.01f);
 assert(s_racers[0].strike.side==-1 && cameraCalls==1);
 fresh();storedPad.sThumbLX=1000;lookDirection={-1,1,0};actions=SampleDriveActions();
 RiderControls(100,actions,true);UpdateKicks(.01f);assert(s_racers[0].strike.side==-1 && cameraCalls==1);
 fresh();OSInputGlobals::GetSingleton()->currKeyStates[s_cfg.keyLeft]=1;consoleOpen=true;
 assert(SampleDriveActions().steer==0);
 //the bicycle pad layout: A is jump, not handbrake, RB boosts, LB kicks
 fresh();storedPad.wButtons=RideControls::PadMask(RideControls::kPadA);actions=SampleDriveActions();
 assert(actions.handbrake==0 && !actions.boost);
 fresh();storedPad.wButtons=RideControls::PadMask(RideControls::kPadRB);actions=SampleDriveActions();
 assert(actions.boost && actions.handbrake==0);
 fresh();s_cfg.boostOn=false;storedPad.wButtons=RideControls::PadMask(RideControls::kPadRB);assert(!SampleDriveActions().boost);
 fresh();storedPad.wButtons=RideControls::PadMask(RideControls::kPadLB);assert(RaceAttackHeld());
 fresh();storedPad.bRightTrigger=255;assert(!RaceAttackHeld() && SampleDriveActions().throttle>.99f);
 puts("PASS production direction keys/controller steering, camera fallback and locked kick side");
}
void contactTargets(){
 for(float dt:{1.f/144,.02f,1.f/30,.1f})for(int side:{-1,1}){
  fresh();s_racers[1].car.p.x=side*200;request(float(side));assert(plays==1 && !rays);
  s_playerSession.cycleAnim.time=.5f;UpdateKicks(dt);assert(!rays && !s_racers[0].strike.spent);
  s_racers[1].car.p.x=side*100;s_playerSession.cycleAnim.time=.5f+dt;UpdateKicks(dt);
  assert(rays==1 && s_kickEffectCount==1 && s_kickEffects[0].targetVehicle==101 && s_racers[0].strike.spent);
  s_entrants=3;s_racers[2].car.p.x=side*90;
  s_racers[1].strike.grace=0;UpdateKicks(dt);assert(rays==1 && s_kickEffectCount==1);
 }
 fresh();s_entrants=3;s_racers[2].car.p.x=200;request(1);
 s_racers[1].car.p.x=200;s_racers[2].car.p.x=100;contact(0);
 assert(s_kickEffectCount==1 && s_kickEffects[0].targetVehicle==102);
 fresh();request(1);rayHit=true;owner=&wall;wall.refID=999;contact(0);
 assert(rays==1 && !s_kickEffectCount && !s_racers[0].strike.spent);
 rayHit=false;owner=nullptr;s_playerSession.cycleAnim.time=.64f;UpdateKicks(.02f);
 assert(rays==2 && s_kickEffectCount==1);
 fresh();request(1);complete=false;contact(0);assert(!s_kickEffectCount && !s_racers[0].strike.spent);
 complete=true;s_playerSession.cycleAnim.time=.67f;UpdateKicks(.1f);assert(rays==1 && !s_kickEffectCount);
 fresh();s_racers[1].car.p.x=-100;request(1);contact(0);assert(!rays && !s_kickEffectCount);
 fresh();s_entrants=3;s_racers[2].car.p.x=-75;request();assert(s_racers[0].strike.side==-1);
 fresh();s_racers[1].car.p.x=200;request();assert(s_racers[0].strike.side==1);
 fresh();s_time=4;UpdateKicks(.01f);assert(plays==1);
 s_racers[0].car.p.x=-200;banks[1].cycleAnim.time=.5f;UpdateKicks(.02f);assert(!s_racers[1].strike.spent);
 s_racers[0].car.p.x=0;banks[1].cycleAnim.time=.6f;UpdateKicks(.02f);
 assert(s_kickEffectCount==1 && s_kickEffects[0].source==1 && s_kickEffects[0].target==0);
 fresh();s_time=4;s_entrants=8;request(1);rayHit=true;owner=&wall;wall.refID=999;
 for(float time:{.5f,.55f,.6f,.65f}){
  for(unsigned i=0;i<8;++i)(i?banks[i].cycleAnim:s_playerSession.cycleAnim).time=time;
  unsigned before=rays;UpdateKicks(.05f);assert(rays-before<=8 && !s_kickEffectCount);
  for(unsigned i=0;i<8;++i)assert(!s_racers[i].strike.spent);
 }
 assert(rays>8);
 for(unsigned i=0;i<8;++i)(i?banks[i].cycleAnim:s_playerSession.cycleAnim).time=.7f;
 unsigned before=rays;UpdateKicks(.05f);assert(rays==before && !s_kickEffectCount);
 puts("PASS late/replacement targets, contact-window retries, fixed side and one hit per swing");
}
int main(){
 kickInput();contactTargets();
 remountWindow();
 fresh();playerAP=9;request();assert(!plays && !apCalls && playerAP==9);
 fresh();request();assert(plays==1 && apCalls==1 && playerAP==90);
 fresh();s_playerSession.cycleAnim.available=false;request();assert(!plays && !apCalls && playerAP==100);
 fresh();request(-1);assert(plays==1 && apCalls==1 && playerAP==90 && !s_racers[0].strike.target);
 fresh();onAP=[](){s_phase=Idle;++s_kickGeneration;};request();assert(apCalls==1 && !s_racers[0].strike.target && !s_kickRequested);
 fresh();s_time=4;s_racers[1].energy.reserve=9;UpdateKicks(.3f);assert(!plays);

 fresh();assert(!RaceAttackHeld() && inputReads==1);attackHeld=true;assert(RaceAttackHeld());
 for(unsigned mode=0;mode<5;++mode){
  fresh();attackHeld=true;if(mode==0)s_aiDriving=true;if(mode==1)s_cfg.bicycle=false;if(mode==2)s_cfg.motorcycle=true;if(mode==3)s_phase=Idle;if(mode==4)inputAvailable=false;
  assert(!RaceAttackHeld() && !inputReads);
 }
 fresh();assert(KickRider(0)==&player && KickRider(1)==&drivers[1]);request();
 assert(plays==1 && !s_racers[0].strike.target && s_racers[0].strike.side==1 && !rays);
 unchangedControls(100);unchangedControls(101);
 UpdateKicks(.1f);assert(!rays);contact(0);assert(rays==1 && s_racers[1].strike.stagger>0 && s_racers[0].strike.spent);
 unchangedControls(100);unchangedControls(101);
 for(unsigned i=0;i<20;++i)UpdateKicks(.01f);assert(rays==1 && plays==1);
 DriveActions a;a.throttle=1;a.reverse=1;a.boost=true;a.steer=.7f;RiderControls(101,a,false);
 assert(a.throttle==1 && a.reverse==1 && a.boost && a.brake==0 && a.steer==.7f);
 fresh();request(-1);assert(plays==1 && !s_racers[0].strike.target && s_racers[0].strike.side==-1);
 contact(0);assert(!rays && !s_kickEffectCount && !s_racers[0].strike.spent);
 fresh();s_entrants=3;s_racers[2].car.p.x=-75;request(1,-1);assert(!s_racers[0].strike.target && s_racers[0].strike.side==-1);
 contact(0);assert(s_kickEffectCount==1 && s_kickEffects[0].targetVehicle==102);
 fresh();s_entrants=3;s_racers[2].car.p.x=-75;request(-1,1);assert(!s_racers[0].strike.target && s_racers[0].strike.side==1);
 contact(0);assert(s_kickEffectCount==1 && s_kickEffects[0].targetVehicle==101);
 fresh();cameraAvailable=false;request(1);assert(plays==1 && s_racers[0].strike.side==1);
 fresh();request();assert(plays==1);RiderControls(100,a,true);UpdateKicks(.01f);assert(plays==1);
 for(float heading:{0.f,kPi*.5f,kPi,-kPi*.5f}){
  Point right={std::cos(heading),-std::sin(heading),0};
  assert(RaceStrike::LookSide(heading,right)==1 && RaceStrike::LookSide(heading,right*-1)==-1);
  assert(!RaceStrike::LookSide(heading,{std::sin(heading),std::cos(heading),0}));
 }
 assert(!RaceStrike::LookSide(0,{0,0,1}) && !RaceStrike::LookSide(NAN,{1,0,0}) && !RaceStrike::LookSide(0,{NAN,0,0}));
 for(unsigned mode=0;mode<12;++mode){
  fresh();request();assert(plays==1);
  switch(mode){
   case 0:complete=false;break;case 1:rayHit=true;owner=&wall;wall.refID=999;break;
   case 2:s_racers[1].car.p.x=200;break;case 3:s_racers[1].remote=true;break;
   case 4:banks[1].airborne=true;break;case 5:banks[1].mountPhase=3;break;
   case 6:drivers[1].loaded=false;break;case 7:drivers[1].dead=true;break;
   case 8:s_racers[1].progress.dnf=true;break;case 9:s_racers[1].progress.finished=true;break;
   case 10:s_racers[1].vehicle=500;break;case 11:s_racers[1].strike.grace=1;break;
  }
  contact(0);assert(s_racers[1].strike.stagger==0 && !s_racers[0].strike.spent);
  unsigned before=rays;complete=true;rayHit=false;owner=nullptr;UpdateKicks(.01f);
  if(mode<2)assert(rays==before+1 && s_kickEffectCount==1 && s_racers[0].strike.spent);
  else assert(rays==before && !s_kickEffectCount);
 }
 for(unsigned mode=0;mode<9;++mode){
  fresh();switch(mode){
   case 0:s_racers[0].car.cycle=false;break;case 1:s_racers[1].car.cycle=false;break;
   case 2:s_playerSession.airborne=true;break;case 3:s_playerSession.mountPhase=3;break;
   case 4:s_playerSession.cycleAnim.active=false;break;case 5:s_playerSession.cycleAnim.available=false;break;
   case 6:s_racers[0].progress.finished=true;break;case 7:s_racers[0].progress.dnf=true;break;
   case 8:s_phase=Countdown;break;
  }
  request();assert(plays==(mode==1 ? 1u : 0u));
 }
 for(unsigned mode=0;mode<4;++mode){
  fresh();if(mode==0)s_racers[1].car.p.x=220;if(mode==1)s_racers[1].car.present=false;
  if(mode==2)s_racers[0].car.speed=s_racers[1].car.speed=0;if(mode==3)drivers[1].dead=true;
  request(-1);assert(plays==1 && !s_racers[0].strike.target && s_racers[0].strike.side==-1);
  contact(0);assert(!rays && !s_kickEffectCount);
  for(unsigned j=0;j<23;++j)UpdateKicks(.1f);assert(!s_racers[0].strike.side && s_racers[0].strike.cooldown>0);
  s_playerSession.cycleAnim.side=0;RiderControls(100,a,false);request(1);assert(plays==1);
  for(unsigned j=0;j<20;++j)UpdateKicks(.1f);RiderControls(100,a,false);request(1);assert(plays==2);
 }
 fresh();s_time=4;UpdateKicks(.01f);assert(s_racers[1].energy.reserve==90 && !apCalls);assert(plays==1 && !s_racers[1].strike.target && s_racers[1].strike.side==-1);
 rayHit=true;owner=&player;contact(1);assert(s_racers[0].strike.stagger>0 && rays==1);
 unchangedControls(100);unchangedControls(101);
 a={};a.throttle=1;a.boost=true;RiderControls(100,a,false);assert(a.throttle==1 && a.brake==0 && a.boost);
 fresh();s_time=4;request();assert(plays==2);
 s_playerSession.cycleAnim.time=banks[1].cycleAnim.time=.6f;UpdateKicks(.01f);
 assert(s_kickEffectCount==2 && s_racers[0].strike.stagger>0 && s_racers[1].strike.stagger>0);
 unchangedControls(100);unchangedControls(101);
 for(unsigned i=0;i<8;++i){UpdateKicks(.1f);unchangedControls(100);unchangedControls(101);}
 assert(s_racers[0].strike.stagger==0 && s_racers[1].strike.stagger==0);
 assert(s_racers[0].strike.cooldown>0 && s_racers[1].strike.cooldown>0);
 fresh();s_time=4;s_entrants=8;UpdateKicks(.01f);assert(plays<=8);
 for(unsigned i=0;i<8;++i)(i?banks[i].cycleAnim:s_playerSession.cycleAnim).time=.6f;
 UpdateKicks(.01f);assert(rays<=8);
 for(float dt:{1.f/30,1.f/60,1.f/144}){
  RaceStrike::State attacker,victim;RaceStrike::Begin(attacker,101,1);assert(RaceStrike::Hit(attacker,victim));
  assert(!RaceStrike::Hit(attacker,victim));for(float t=0;t<.8f;t+=dt)RaceStrike::Advance(victim,dt);
  assert(victim.stagger==0 && victim.grace>0);for(float t=0;t<2;t+=dt)RaceStrike::Advance(victim,dt);assert(victim.grace==0);
 }
 fresh();Car from=s_racers[0].car,to=s_racers[1].car;assert(RaceStrike::Reach(from,to)==1);
 to.p.x=-100;assert(RaceStrike::Reach(from,to)==-1);to.p.y=100;assert(!RaceStrike::Reach(from,to));
 to=s_racers[1].car;to.p.z=61;assert(!RaceStrike::Reach(from,to));to.p.z=0;to.heading=kPi;assert(!RaceStrike::Reach(from,to));
 to.heading=0;to.speed=20;assert(!RaceStrike::Reach(from,to));to.speed=NAN;assert(!RaceStrike::Reach(from,to));
 fresh();request();contact(0);assert(damageCalls==0 && !impactSounds && s_kickEffectCount==1);
 drivers[1].position={100,200,300};
 s_kickEffects[0].knock=true;DispatchKicks();
 assert(damageCalls==1 && impactSounds==1 && knockCalls==1 && drivers[1].health==90 && drivers[1].lastAttacker==20);
 assert(speechCalls==1 && speechTarget==1);
 assert(lastImpact.x==100 && lastImpact.y==200 && lastImpact.z==300);
 DispatchKicks();assert(impactSounds==1 && damageCalls==1 && speechCalls==1);
 auto& npc=s_racers[1];assert(npc.knockedOff && !npc.mounted && !npc.progress.dnf && RecoveringKick(101,201));
 npc.progress.distance=500;npc.progress.next=3;npc.progress.laps=2;npc.energy.reserve=32;
 drivers[1].knocked=true;
 for(unsigned i=0;i<40;++i)assert(UpdateKickRecovery(1,.1f));
 assert(!readyCalls && npc.progress.distance==500 && npc.progress.next==3 && npc.progress.laps==2);
 drivers[1].knocked=false;assert(UpdateKickRecovery(1,.1f) && readyCalls==1 && npc.knockedOff);
 readySucceeds=true;assert(UpdateKickRecovery(1,.1f) && !npc.knockedOff && npc.mounted && !npc.progress.dnf);
 assert(npc.energy.reserve==32);
 assert(!UpdateKickRecovery(1,.1f) && npc.progress.next==3 && npc.previous.x==npc.car.p.x);
 fresh();s_time=4;UpdateKicks(.01f);contact(1);s_kickEffects[0].knock=true;DispatchKicks();
 assert(damageCalls==1 && impactSounds==1 && player.health==90 && player.lastAttacker==201 && s_racers[0].knockedOff);
 assert(!speechCalls);
 playerVehicle=0;for(unsigned i=0;i<30;++i)assert(UpdateKickRecovery(0,.1f));
 assert(!s_racers[0].progress.dnf && s_racers[0].knockedOff && !readyCalls);
 playerVehicle=100;s_playerSession.mountPhase=1;assert(UpdateKickRecovery(0,.1f) && s_racers[0].knockedOff);
 s_playerSession.mountPhase=0;assert(UpdateKickRecovery(0,.1f) && !s_racers[0].knockedOff);
 playerVehicle=0;assert(UpdateKickRecovery(0,.1f) && !s_racers[0].progress.dnf);
 for(unsigned mode=0;mode<8;++mode){
  fresh();request();contact(0);s_kickEffects[0].knock=true;
  switch(mode){
   case 0:onDamage=[](){++s_kickGeneration;s_phase=Running;};break;
   case 1:onDamage=[](){drivers[1].refID=999;};break;
   case 2:onDamage=[](){player.refID=999;};break;
   case 3:onDamage=[](){s_racers[1].vehicle=999;};break;
   case 4:drivers[1].ghost=true;break;
   case 5:onKnock=[](){++s_kickGeneration;s_racers[1]={};s_phase=Idle;};break;
   case 6:knockSucceeds=false;break;
   case 7:onDamage=[](){drivers[1].dead=true;};break;
  }
  DispatchKicks();assert(!s_kickEffectCount);
  assert(impactSounds==(mode==4 ? 0u : 1u));
  if(mode==4)assert(!damageCalls && !knockCalls);else assert(damageCalls==1);
  if(mode<5 || mode==7)assert(!knockCalls);
  if(mode!=6)assert(!speechCalls);
  if(mode==6)assert(!s_racers[1].knockedOff && s_racers[1].mounted);
 }
 fresh();request();contact(0);s_kickEffects[0].knock=true;
 s_kickEffects[1]={1,0,101,100,201,20,true};s_kickEffectCount=2;
 onDamage=[](){++s_kickGeneration;s_phase=Running;};DispatchKicks();assert(damageCalls==1 && !knockCalls && !s_kickEffectCount);
 assert(impactSounds==1);
 fresh();s_entrants=3;request();contact(0);s_kickEffects[0].knock=false;
 s_kickEffects[1]={0,2,100,102,20,202,false};s_kickEffectCount=2;
 onSpeech=[](){++s_kickGeneration;s_phase=Idle;s_racers[2]={};};
 DispatchKicks();assert(damageCalls==1 && speechCalls==1 && !s_kickEffectCount);
 fresh();s_entrants=3;s_kickEffects[0]={1,2,101,102,201,202,false};s_kickEffectCount=1;
 DispatchKicks();assert(damageCalls==1 && speechCalls==1 && speechTarget==2);
 for(unsigned mode=0;mode<6;++mode){
  fresh();request();
  switch(mode){
   case 0:complete=false;break;
   case 1:rayHit=true;owner=&wall;break;
   case 2:s_racers[1].car.p.x=200;break;
  }
  contact(0);
  switch(mode){
   case 3:drivers[1].refID=999;break;
   case 4:s_racers[1].vehicle=999;break;
   case 5:s_phase=Results;break;
  }
  DispatchKicks();assert(!impactSounds && !damageCalls && !speechCalls);
 }
 fresh();s_racers[0].knockedOff=true;s_racers[0].mounted=false;pushPending=true;
 assert(UpdateKickRecovery(0,.1f) && s_racers[0].knockedOff && !s_racers[0].progress.dnf);
 pushPending=false;assert(UpdateKickRecovery(0,.1f) && !s_racers[0].knockedOff);
 for(unsigned mode=0;mode<4;++mode){
  fresh();s_racers[1].knockedOff=true;s_racers[1].mounted=false;
  if(mode==0)vehicleExists=false;if(mode==1)vehicleHP=0;if(mode==2)drivers[1].dead=true;if(mode==3)drivers[1].refID=999;
  assert(UpdateKickRecovery(1,.1f) && s_racers[1].progress.dnf && !readyCalls);
 }
 puts("PASS native damage attribution, deferred callbacks, recoverable player/NPC knock-offs and frozen checkpoints");
 puts("PASS one positioned random impact per accepted player/NPC hit, silent misses/blocked/stale/ghost contacts");
 puts("PASS NPC HIT topic after confirmed player/NPC kicks, including knock-offs; no player bark or stale/missed/dead target speech, and callback invalidation stops pending hits");
 puts("PASS production player/NPC kick controls, native contact/LOS retries, cooldowns, one landed hit, victim grace, lifecycle gates and bounded eight-rider field");
}
'''

def block(source,marker):
 a=source.index(marker);b=source.index('{',a)+1;depth=1
 while depth:
  depth+=(source[b]=='{')-(source[b]=='}');b+=1
 return source[a:b]

with TemporaryDirectory(prefix="race-kicks-") as directory:
    cpp = Path(directory) / "test.cpp"
    exe = Path(directory) / "test"
    core = legacy_transition_schema((root / "Drivables.cpp").read_text())
    inputs = "\n".join(function(name,core) for name in ("KeyHeld","RaceAttackHeld"))
    sampler = (root / 'drivables/PlayerDriveInput.cpp').read_text()
    inputs += "\nnamespace PlayerDriveInput {DriveActions Sample(const decltype(s_cfg)&,bool,float); }\n"
    held = sampler[sampler.index('\tstatic float s_testDriveMps'):]
    inputs += 'unsigned DrivablesFrame(){return 0;}\n' + held[:held.index('\n\n')].replace('UInt32', 'unsigned') + "\n"
    inputs += block(sampler, '\tfloat ShapePadAxis(') + "\n"
    inputs += block(sampler, '\tDriveActions PlayerDriveInput::Sample(').replace('const Config& config','const decltype(s_cfg)& config').replace('MountInput::Pad()','&storedPad') + "\n"
    inputs += block(core, '\tstatic DriveActions SampleDriveActions()')
    cpp.write_text(fixture + inputs + "\n" + "\n".join(function(name) for name in ("RiderControls", "KickRider", "UpdateKicks", "DispatchKicks", "RecoveringKick", "RecoverKick", "UpdateKickRecovery")) + tests)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie", "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
