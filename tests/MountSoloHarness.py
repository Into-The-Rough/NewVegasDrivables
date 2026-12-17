"""Check kick timing/cancellation at the extracted native-owner boundary."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/MountSolo.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include <initializer_list>
using UInt8=unsigned char;using UInt32=unsigned;
class TESObjectREFR{};class Actor:public TESObjectREFR{};
class PlayerCharacter:public Actor{public:struct{float z=0;}rotation;};
struct BSAnimGroupSequence{float beginKeyTime=0,endKeyTime=1,lastScaledTime=0;};
struct AnimData{enum{kSequence_Movement=1};BSAnimGroupSequence* animSequence[8]={};};
#include "drivables/RideControlsPolicy.h"
#include "drivables/MountSolo.h"
#include "drivables/RideContinuation.h"
namespace Drivables::RideContinuation {
 Token Capture(Actor*,AnimData*,bool){return {};}
 bool Current(const Token&){return true;}
}
namespace Drivables {
namespace Hints { inline void Used(const char*) {} }
 struct Config{float mountRunThreshold=140;bool mountTransitions=true;unsigned keyHorn=0,keyForward=1,keyRight=2,keyLeft=3;bool livingMount=true,horseAppearance=true;char mountHornClip[128]="";float mountHornSeconds=0,mountHornStrikeAt=0;bool mountHornStrikeFront=true;char mountHornRunClip[128]="";float mountHornRunSeconds=0,mountHornRunStrikeAt=0;};
 namespace MountAbility{bool Kick(const Config& c){return c.livingMount&&c.horseAppearance;}bool HornClip(const Config& c){return c.livingMount&&c.mountHornClip[0];}bool HornRunClip(const Config& c){return c.livingMount&&c.mountHornRunClip[0]&&c.mountHornRunSeconds>0;}bool Horn(const Config& c){return Kick(c)||HornClip(c)||HornRunClip(c);}}
 unsigned playedClip=255;const Config* playedProfile=nullptr;
 bool keys[4]={};bool accept=true,playing=false,release=true,pivot=false;unsigned reset=0,hits=0;bool front=false;
 std::vector<int> calls;
 bool KeyHeld(unsigned key){return keys[key];}
 namespace RideControls {
  bool Held(Action action){
   Config keysOf;
   switch(action){
   case Action::Horn:return KeyHeld(keysOf.keyHorn);
   case Action::MoveForward:return KeyHeld(keysOf.keyForward);
   case Action::MoveRight:return KeyHeld(keysOf.keyRight);
   case Action::MoveLeft:return KeyHeld(keysOf.keyLeft);
   default:assert(false);return false;
   }
  }
 }
 void ResetMountKickContext(){++reset;calls.push_back(2);}
 void DeliverMountKick(Actor*,PlayerCharacter*,bool f){++hits;front=f;calls.push_back(4);}
 const char* LivingMountSlotText(Actor*){return "slot";}
 void* GetVehicleAnimData(Actor*){static AnimData data;return &data;}
 void Log(const char*,...){}
}
namespace HorseMount {
 float ActionSweepRate(){return 0;}
 bool PivotActive(){return Drivables::pivot;}
 bool ReleasePivot(){Drivables::calls.push_back(0);bool was=Drivables::pivot;Drivables::pivot=false;return was;}
 bool PlaySoloClip(TESObjectREFR*,unsigned clip,const Drivables::Config* profile){Drivables::calls.push_back(1);Drivables::playedClip=clip;Drivables::playedProfile=profile;if(!Drivables::accept)return false;Drivables::playing=true;return true;}
 float SoloClipSeconds(unsigned c,const Drivables::Config* profile){
  if(c==kSoloMountHorn)return profile?profile->mountHornSeconds:0;
  if(c==kSoloMountHornRun)return profile?profile->mountHornRunSeconds:0;
  if(c==kSoloTrotLeft135||c==kSoloTrotRight135)return .8f;
  if(c==kSoloCanterLeft135||c==kSoloCanterRight135)return .666667f;
  return c==kSoloWalkLeft135||c==kSoloWalkRight135?1.066667f:c==kSoloWalkLeft180||c==kSoloWalkRight180?2.133333f:1;
 }
 float SoloClipSweepDegrees(unsigned c){
  switch(c){
  case kSoloWalkLeft135:case kSoloTrotLeft135:case kSoloCanterLeft135:return -135;
  case kSoloWalkRight135:case kSoloTrotRight135:case kSoloCanterRight135:return 135;
  case kSoloWalkLeft180:return -180;case kSoloWalkRight180:return 180;default:return 0;
  }
 }
 const char* SoloClipName(unsigned){return "kick";}
 const char* LastActionName(){return "pair";}
 void HoldSoloClipRate(TESObjectREFR*,unsigned,float){Drivables::calls.push_back(3);}
 bool SoloClipActive(TESObjectREFR*){return Drivables::playing;}
 bool StopSoloClip(TESObjectREFR*){if(!Drivables::release)return false;Drivables::playing=false;return true;}
}
'''
tests = r'''
int main(){
 using namespace Drivables;
 Actor horse;PlayerCharacter rider;Config cfg;LivingMount::State motion{};LivingMount::Input command{};
 MountSolo::Input in{0,255,0,false,false,true,false,false,false,false,false,0};
 MountSolo::State state;
 auto tick=[&](float dt){return MountSolo::Update(state,&horse,&rider,cfg,motion,command,in,dt);};
 for(unsigned group:{LivingMount::kFastForwardGroup,LivingMount::kDodgeForwardGroup,LivingMount::kJumpLoopForwardGroup}){
  for(float sign:{-1.f,1.f})for(float angle:{75.f,130.f}){
   MountSolo::State turn;
   LivingMount::State body{};body.speed=200;body.running=true;
   MountSolo::Input view=in;view.viewSteer=true;view.viewYaw=sign*angle*.01745329f;view.locomotionGroup=group;
   LivingMount::Input reins{};reins.forward=1;reins.cap=320;
   auto frame=[&](){return MountSolo::Update(turn,&horse,&rider,cfg,body,reins,view,1.f/60);};
   playing=false;frame();
   if(group==LivingMount::kJumpLoopForwardGroup||angle==75){assert(turn.livingMountSolo==255);continue;}
   unsigned clip=group==LivingMount::kDodgeForwardGroup?(sign<0?HorseMount::kSoloCanterLeft135:HorseMount::kSoloCanterRight135)
      :(sign<0?HorseMount::kSoloTrotLeft135:HorseMount::kSoloTrotRight135);
   assert(turn.livingMountSolo==clip && frame()*sign>0);
   GatherMountTurn(reins,turn,92);assert(reins.cap==92);
   if(sign>0)view.viewSteer=false;else reins.brake=1;
   assert(frame()==0 && turn.livingMountSolo==255 && turn.livingMountSoloSweepReleased);
   reins.cap=320;GatherMountTurn(reins,turn,92);assert(reins.cap==320);
  }
 }
 command.forward=1;tick(.016f);assert(state.livingMountSolo==HorseMount::kSoloWalkStart);
 for(unsigned frame=0;frame<180;++frame){
  command={};command.brake=1;
  tick(.016f);
  assert(state.livingMountSolo==255&&!playing);
 }
 command={};command.forward=1;
 tick(.016f);assert(state.livingMountSolo==HorseMount::kSoloWalkStart);
 command={};
 for(unsigned direction=0;direction<4;++direction){
  state={};keys[0]=true;for(unsigned k=1;k<4;++k)keys[k]=k==direction;
  calls.clear();unsigned h=hits,r=reset;accept=true;playing=false;
  tick(0.01f);assert(reset==r+1&&hits==h);
  assert((calls==std::vector<int>{0,1,2,3}));
  unsigned want=direction==1?HorseMount::kSoloAttackFrontLegs:direction==2?HorseMount::kSoloAttackBackLegRight:direction==3?HorseMount::kSoloAttackBackLeg:HorseMount::kSoloAttackBackLegs;
  assert(state.livingMountSolo==want);
  keys[0]=false;for(unsigned i=0;i<99;++i)tick(0.01f);
  assert(hits==h+1&&front==(direction==1));
 }
 state={};playing=false;accept=false;keys[0]=true;unsigned r=reset,h=hits;
 tick(0.01f);assert(state.livingMountSolo==255&&reset==r&&hits==h);
 state={};accept=true;tick(0.01f);in.inAir=true;release=false;keys[0]=false;
 tick(0.1f);assert(state.livingMountSolo!=255&&state.livingMountSoloTimer==0);
 for(unsigned i=0;i<10;++i)tick(0.1f);
 assert(hits==h);release=true;tick(0.01f);assert(state.livingMountSolo==255);
 //a second bank starts without the first bank's pending action or key edge.
 MountSolo::State other;assert(other.livingMountSolo==255&&!other.livingMountKickKeyDown);
 other=state;assert(other.livingMountSoloCooldown==state.livingMountSoloCooldown);
 puts("mount solo: directional selection, native refusal, reset/call order, single strike, cancellation retry and bank defaults PASS");
 {
  //a profile horn clip takes the key over the kicks, strikes once at its own time, a call never strikes
  struct Case{bool horse;float seconds,strikeAt;bool front;};
  for(Case c:{Case{false,1.667f,.933f,true},Case{false,3.f,0.f,true},Case{false,1.f,.4f,false},Case{true,1.667f,.933f,true}}){
   Config creature;creature.horseAppearance=c.horse;strcpy(creature.mountHornClip,"Creatures\\DrvBighorner\\idleanims\\mtspecialidle_headbutt.kf");
   creature.mountHornSeconds=c.seconds;creature.mountHornStrikeAt=c.strikeAt;creature.mountHornStrikeFront=c.front;
   MountSolo::State solo;MountSolo::Input foot=in;foot.inAir=false;LivingMount::State still{};LivingMount::Input none{};
   playing=false;accept=true;release=true;for(bool& k:keys)k=false;keys[0]=true;keys[1]=true;
   unsigned h=hits;calls.clear();
   MountSolo::Update(solo,&horse,&rider,creature,still,none,foot,.01f);
   assert(solo.livingMountSolo==HorseMount::kSoloMountHorn&&playedClip==HorseMount::kSoloMountHorn&&playedProfile==&creature);
   assert(std::fabs(solo.livingMountSoloLength-c.seconds)<1e-6f&&(calls==std::vector<int>{0,1,2,3}));
   keys[0]=keys[1]=false;
   float elapsed=0;unsigned struckAt=0;
   for(unsigned i=1;solo.livingMountSolo!=255&&i<1000;++i){
    MountSolo::Update(solo,&horse,&rider,creature,still,none,foot,.01f);elapsed+=.01f;
    if(hits>h&&!struckAt){struckAt=i;assert(front==c.front);}
    if(c.strikeAt>0&&!struckAt)assert(elapsed<c.strikeAt+.02f);
   }
   assert(solo.livingMountSolo==255);
   assert(hits==h+(c.strikeAt>0?1u:0u));
   if(c.strikeAt>0)assert(elapsed>=c.strikeAt-.02f);
  }
  //a call gives way to the rider moving off, a strike plays through it
  for(float strikeAt:{0.f,.867f}){
   Config creature;creature.horseAppearance=false;strcpy(creature.mountHornClip,"Creatures\\DrvBrahmin\\idleanims\\mtspecialidle_lmoo.kf");
   creature.mountHornSeconds=1.667f;creature.mountHornStrikeAt=strikeAt;
   MountSolo::State solo;MountSolo::Input foot=in;foot.inAir=false;LivingMount::State still{};LivingMount::Input none{},go{};go.forward=1;
   playing=false;accept=true;release=true;for(bool& k:keys)k=false;keys[0]=true;
   MountSolo::Update(solo,&horse,&rider,creature,still,none,foot,.01f);keys[0]=false;
   assert(solo.livingMountSolo==HorseMount::kSoloMountHorn);
   MountSolo::Update(solo,&horse,&rider,creature,still,go,foot,.01f);
   assert((solo.livingMountSolo==255)==(strikeAt<=0));
   for(unsigned i=0;solo.livingMountSolo!=255&&i<1000;++i)MountSolo::Update(solo,&horse,&rider,creature,still,none,foot,.01f);
   assert(solo.livingMountSolo==255);playing=false;
  }
  //above a walk the key plays the run clip, the reins stay live under it and the blow lands once at its own time
  {
   Config creature;creature.horseAppearance=false;strcpy(creature.mountHornClip,"stand.kf");strcpy(creature.mountHornRunClip,"run.kf");
   creature.mountHornSeconds=1.667f;creature.mountHornStrikeAt=.867f;creature.mountHornRunSeconds=1.2f;creature.mountHornRunStrikeAt=.933f;
   MountSolo::State solo;MountSolo::Input foot=in;foot.inAir=false;LivingMount::State fast{};fast.speed=450;fast.running=true;LivingMount::Input go{};go.forward=1;go.sprint=true;
   playing=false;accept=true;release=true;for(bool& k:keys)k=false;keys[0]=true;unsigned h=hits;
   MountSolo::Update(solo,&horse,&rider,creature,fast,go,foot,.01f);keys[0]=false;
   assert(solo.livingMountSolo==HorseMount::kSoloMountHornRun&&playedClip==HorseMount::kSoloMountHornRun&&playedProfile==&creature);
   assert(std::fabs(solo.livingMountSoloLength-1.2f)<1e-6f&&!IsMountStandClip(solo.livingMountSolo)&&IsMountHornClip(solo.livingMountSolo));
   float elapsed=0,struck=0;
   for(unsigned i=0;solo.livingMountSolo!=255&&i<1000;++i){
    MountSolo::Update(solo,&horse,&rider,creature,fast,go,foot,.01f);elapsed+=.01f;
    if(hits>h&&struck==0){struck=elapsed;assert(front);}
   }
   assert(hits==h+1&&std::fabs(struck-.933f)<.03f&&elapsed>=1.18f&&elapsed<1.25f);
   //a mount with no run clip keeps the key for a walk or a stand
   Config standing=creature;standing.mountHornRunClip[0]=0;MountSolo::State none;playing=false;keys[0]=true;h=hits;
   MountSolo::Update(none,&horse,&rider,standing,fast,go,foot,.01f);keys[0]=false;
   assert(none.livingMountSolo==255&&hits==h);
   //the same mount at a stand still plays its planted clip
   LivingMount::State still{};LivingMount::Input idle{};MountSolo::State plant;playing=false;keys[0]=true;
   MountSolo::Update(plant,&horse,&rider,creature,still,idle,foot,.01f);keys[0]=false;
   assert(plant.livingMountSolo==HorseMount::kSoloMountHorn&&IsMountStandClip(plant.livingMountSolo));playing=false;
  }
  //a mount with neither kicks nor a horn clip ignores the key
  Config bare;bare.horseAppearance=false;MountSolo::State solo;MountSolo::Input foot=in;foot.inAir=false;LivingMount::State still{};LivingMount::Input none{};
  playing=false;keys[0]=true;calls.clear();unsigned h=hits;
  MountSolo::Update(solo,&horse,&rider,bare,still,none,foot,.01f);
  assert(solo.livingMountSolo==255&&calls.empty()&&hits==h);keys[0]=false;
  //a horse with no horn clip still picks its directional kick
  Config plain;MountSolo::State kick;playing=false;keys[0]=true;keys[1]=true;
  MountSolo::Update(kick,&horse,&rider,plain,still,none,foot,.01f);
  assert(kick.livingMountSolo==HorseMount::kSoloAttackFrontLegs&&playedProfile==&plain);
  for(bool& k:keys)k=false;playing=false;
 }
 puts("mount solo horn clip: profile clip replaces the kicks, strikes once at fMountHornStrikeAt facing bMountHornStrikeFront, a call clip never strikes, a bare mount ignores the key PASS");
 {
  //a turn clip from a stop sweeps the remaining error over its remaining time, lands
  //on the view and hands the heading back without a carried yaw
  LivingMount::Params ride={708.75f,91.875f,183.75f,75,216.7685f,140,708.75f,620,336,260,84.375f,.8f,.5f,.65f,507.2f,420,.5f,.3f};
  float worstMiss=0,worstPeak=-180;
  //a hair past 100 and 150 so float rounding cannot drop the view under the clip thresholds
  for(float target:{100.1f,120.f,150.1f,170.f})for(float sign:{1.f,-1.f})for(float fps:{30.f,60.f,144.f}){
   MountSolo::State turn;playing=false;accept=true;release=true;for(bool& k:keys)k=false;
   LivingMount::State body={0,0,false,false,false,0,0,false};
   MountSolo::Input view{0,255,0,false,false,true,false,false,false,false,true,0,sign*target*.01745329f};
   float dt=1/fps,peak=0,fastest=0;unsigned clip=255;
   for(int i=0;i<(int)std::lround(6*fps);++i){
    LivingMount::Input reins={1,0,0,LivingMount::ViewSteer(view.viewYaw,body.heading,1,0,35),false,false,0,0};
    float sweep=MountSolo::Update(turn,&horse,&rider,cfg,body,reins,view,dt);
    if(turn.livingMountSolo!=255&&clip==255)clip=turn.livingMountSolo;
    if(turn.livingMountSoloSweepReleased)body.yawRate=0;
    reins.sweepYaw=sweep;fastest=std::fmax(fastest,std::fabs(sweep));
    LivingMount::Step(body,ride,reins,91.875f,dt);
    peak=std::fmax(peak,sign*LivingMount::WrapAngle(body.heading)/.01745329f);
   }
   float landed=sign*LivingMount::WrapAngle(body.heading)/.01745329f;
   bool wide=clip==HorseMount::kSoloWalkLeft180||clip==HorseMount::kSoloWalkRight180;
   assert(clip==(sign<0?(wide?HorseMount::kSoloWalkLeft180:HorseMount::kSoloWalkLeft135)
    :(wide?HorseMount::kSoloWalkRight180:HorseMount::kSoloWalkRight135))&&wide==(target>150));
   assert(std::fabs(landed-target)<=3&&peak<=target+.05f&&fastest<=LivingMount::kSoloTurnRateLimit+.001f);
   worstMiss=std::fmax(worstMiss,std::fabs(landed-target));worstPeak=std::fmax(worstPeak,peak-target);
  }
 printf("turn clips 100 to 170 degrees at 30 to 144 fps: worst miss %.2f, worst peak past the view %.2f degrees\n",worstMiss,worstPeak);
 }
 puts("mount solo turns: 135 and 180 clips land within 3 degrees of the view, never sweep past it and never outrun the solo turn limit PASS");
 {
  //the clip follows a view that keeps moving, further out or back inside the turn
  LivingMount::Params ride={708.75f,91.875f,183.75f,75,216.7685f,140,708.75f,620,336,260,84.375f,.8f,.5f,.65f,507.2f,420,.5f,.3f};
  for(float later:{125.f,60.f}){
   MountSolo::State turn;playing=false;accept=true;release=true;for(bool& k:keys)k=false;
   LivingMount::State body={0,0,false,false,false,0,0,false};
   MountSolo::Input view{0,255,0,false,false,true,false,false,false,false,true,0,110*.01745329f};
   float dt=1/60.f,peak=0;
   for(int i=0;i<360;++i){
    if(i==24)view.viewYaw=later*.01745329f;
    LivingMount::Input reins={1,0,0,LivingMount::ViewSteer(view.viewYaw,body.heading,1,0,35),false,false,0,0};
    float sweep=MountSolo::Update(turn,&horse,&rider,cfg,body,reins,view,dt);
    if(turn.livingMountSoloSweepReleased)body.yawRate=0;
    reins.sweepYaw=sweep;LivingMount::Step(body,ride,reins,91.875f,dt);
    if(i>=24)peak=std::fmax(peak,LivingMount::WrapAngle(body.heading)/.01745329f);
   }
   float landed=LivingMount::WrapAngle(body.heading)/.01745329f;
   assert(std::fabs(landed-later)<=3&&peak<=later+.05f);
  }
 }
 puts("mount solo turns: a view moved during the clip is followed out and back without a swing past it PASS");
}
'''
with TemporaryDirectory() as folder:
    cpp = Path(folder) / 'solo.cpp'
    cpp.write_text(fixture + source + tests)
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer','-no-pie']]:
        exe = Path(folder) / 'solo'
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
