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
 struct Config{float mountRunThreshold=140;bool mountTransitions=true;unsigned keyHorn=0,keyForward=1,keyRight=2,keyLeft=3;};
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
 bool PlaySoloClip(TESObjectREFR*,unsigned){Drivables::calls.push_back(1);if(!Drivables::accept)return false;Drivables::playing=true;return true;}
 float SoloClipSeconds(unsigned c){return c==kSoloWalkLeft135||c==kSoloWalkRight135?1.066667f:c==kSoloWalkLeft180||c==kSoloWalkRight180?2.133333f:1;}
 float SoloClipSweepDegrees(unsigned c){return c==kSoloWalkLeft135?-135.f:c==kSoloWalkRight135?135.f:c==kSoloWalkLeft180?-180.f:c==kSoloWalkRight180?180.f:0;}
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
