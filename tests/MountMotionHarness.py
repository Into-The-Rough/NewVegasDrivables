"""Exact actual-owner motion replay with native publication and live configuration."""
from pathlib import Path
from SuspensionFixtureSchema import legacy_bank_schema
import argparse,re,subprocess
ROOT=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--native',action='store_true');p.add_argument('--source',type=Path);args=p.parse_args()
WORK=ROOT/'build/core_to_5000/mount_motion/replay'/('native' if args.native else 'host');WORK.mkdir(parents=True,exist_ok=True)
old=subprocess.check_output(['git','show','a15ca2e3:Drivables.cpp'],cwd=ROOT,text=True)
current=(args.source or ROOT/'Drivables.cpp').read_text()
current = legacy_bank_schema(current, ('drivetrain', 'planarMotion', 'chassisPresentation'))
if 'MountMotion::Prepare(' not in current:current=(ROOT/'build/core_to_5000/mount_motion/integration_preview/Drivables.cpp').read_text()
current=current.replace('s_cur->navigation.cruise','s_cur->rideCruise')
def fn(s,m):
 a=s.index(m);b=s.index('{',a);i=b;d=1
 while d:i+=1;d+=(s[i]=='{')-(s[i]=='}')
 return s[a:i+1]
def strip(s):return '\n'.join(l for l in s.splitlines() if not l.startswith(('#include','#pragma once')))
fixture=r'''
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#ifdef _MSC_VER
#include <Windows.h>
#include "internal/base_defs.h"
static_assert(sizeof(UInt32)==4);
#else
#define __thiscall
#endif
#include "drivables/MountMotion.h"
#include "drivables/HorseAnimTrace.h"
namespace HorseAnimTrace { Frame frame{}; Frame* Current(unsigned horse) {return horse == 42 ? &frame : nullptr;} }
#include "drivables/MountSwimPolicy.h"
#include "drivables/HorseExperiencePolicy.h"
void Event(const char*);
class ActorMover {public:
'''+fn((ROOT/'nvse/GameObjects.h').read_text(),'enum MovementFlags')+r''';
 UInt8 forcedMoveMode=0;UInt32 forcedMovementFlags=0;
 virtual void ForceMoveMode(UInt32 flags){Event("move-mode");forcedMoveMode=1;forcedMovementFlags=flags;}
};
class TESObjectREFR {public:float angle=0; UInt32 refID=42;struct {float x=0,y=0,z=0;} rotation;};
void Log(const char*, ...) {}
class Actor:public TESObjectREFR {public:ActorMover* actorMover=nullptr;};
namespace Drivables {
constexpr UInt32 kRide_Companion=4;
struct Bank {MountMotion::State mountMotion;Config cfg;UInt32 vehicleID=10,rideSource=0;float rideCruise=0,speed=0,heading=0,worldX=0,worldY=0;}bank,*s_cur=&bank;
struct {UInt32 vehRefID=0;}s_playerSession;
Actor horse;ActorMover mover;
std::vector<std::string> calls;
unsigned bits(float f){unsigned v;memcpy(&v,&f,4);return v;}
namespace HorseOwnership {HorseExperiencePolicy::State Experience(UInt32 id){Event("experience");return HorseExperiencePolicy::Generate(id);}}
#ifdef _MSC_VER
UInt32 __fastcall Angle(TESObjectREFR* actor,void*,float x,float y,float z)
#else
UInt32 Angle(TESObjectREFR* actor,float x,float y,float z)
#endif
{assert(actor==&horse&&x==0&&y==0);Event("angle");actor->angle=z;return 1;}
using SetAngleFn=UInt32(__thiscall*)(TESObjectREFR*,float,float,float);
const SetAngleFn SetAngleZ=(SetAngleFn)&Angle;
'''+fn((ROOT/'drivables/MountAnimation.cpp').read_text(),'UInt32 LivingMountMoveMode(')+fn((ROOT/'drivables/MountAnimation.cpp').read_text(),'bool SetLivingMountMoveMode(')+r'''
}
void Event(const char* event){using namespace Drivables;auto& s=bank.mountMotion;char out[512];snprintf(out,sizeof(out),"%s|%08x,%08x,%08x,%08x,%u,%u,%u,%u,%08x,%d,%u,%08x",event,bits(bank.speed),bits(bank.heading),bits(bank.worldX),bits(bank.worldY),unsigned(s.running),unsigned(s.sprinting),unsigned(s.cantering),unsigned(s.galloping),bits(s.yawRate),s.steerSide,unsigned(s.locomotionGroup),bits(horse.angle));calls.emplace_back(out);}
'''+strip((ROOT/'drivables/MountMotion.cpp').read_text())+'\n'
fields={'s_livingMountLocomotionGroup':'mountMotion.locomotionGroup','s_livingMountRunning':'mountMotion.running','s_livingMountSprinting':'mountMotion.sprinting','s_livingMountCantering':'mountMotion.cantering','s_livingMountGalloping':'mountMotion.galloping','s_livingMountYawRate':'mountMotion.yawRate','s_livingMountSteerSide':'mountMotion.steerSide','s_speed':'speed','s_heading':'heading','s_moveWX':'worldX','s_moveWY':'worldY','s_cfg':'cfg','s_vehRefID':'vehicleID'}
fixture+='\n'.join(f'#define {a} (s_cur->{b})' for a,b in fields.items())+'\n'
for ns,text in [('Frozen',old),('Bridge',current)]:
 fixture+='namespace Drivables::'+ns+' {\n'
 for method,marker,ai in [('Player','static void UpdateLivingMount(',False),('Ai','static void UpdateAiLivingMount(',True)]:
  src=fn(text,marker)
  if ns=='Frozen':
   a=src.index('LivingMount::State state = {')
   b=src.index('\n\t\tLivingMount::Input command =',a) if ai else src.index('params.acceleration *= horseSpeed;',a)+len('params.acceleration *= horseSpeed;')
   prepare=src[a:b]+'\nreturn {state,params};'
   a=src.index('LivingMount::Output motion = LivingMount::Step(');b=src.index('s_livingMountLocomotionGroup = (UInt8)motion.animationGroup;',a)+len('s_livingMountLocomotionGroup = (UInt8)motion.animationGroup;')
   advance=src[a:b]+'\nreturn motion;'
  else:
   a=src.index('UInt32 experienceHorse =') if ai else src.index('MountMotion::Plan plan =')
   b=src.index('auto& params = plan.params;',a)+len('auto& params = plan.params;')
   prepare=src[a:b]+'\nreturn plan;'
   a=src.index('motion = MountMotion::Advance(');b=src.index(';',a)+1
   advance='LivingMount::Output '+src[a:b]+'\nreturn motion;'
  fixture+='MountMotion::Plan Prepare'+method+'(bool actionLocked,bool actionCoasts){\n'+prepare+'\n}\n'
  fixture+='LivingMount::Output Advance'+method+'(MountMotion::Plan& plan,const LivingMount::Input& command,bool s_livingMountSwimming,float dt,bool footworkStepping=false){Actor* mount=&horse;auto& state=plan.motion;auto& params=plan.params;\n'+advance+'\n}\n'
 src=fn(text,'static void UpdateLivingMount(')
 if ns=='Frozen':cap=fn(src,'if (s_livingMountSolo == HorseMount::kSoloWalkStart && s_livingMountSoloTimer > 0').replace('s_livingMountSolo == HorseMount::kSoloWalkStart','starting')
 else:
  a=src.index('MountMotion::CapWalkStart(');b=src.index(';',a)+1;cap=src[a:b].replace('s_livingMountSolo == HorseMount::kSoloWalkStart','starting')
 fixture+='void Cap(LivingMount::Input& command,bool starting,float s_livingMountSoloTimer){\n'+cap+'\n}\n}\n'
fixture+='\n'.join('#undef '+a for a in fields)+'\n'
fixture+=r'''
using namespace Drivables;
std::vector<unsigned> Snapshot(const MountMotion::Plan& p,const LivingMount::Input& c,const LivingMount::Output& o){
 auto& m=bank.mountMotion;std::vector<unsigned> out={m.locomotionGroup,unsigned(m.running),unsigned(m.sprinting),unsigned(m.cantering),unsigned(m.galloping),unsigned(m.steerSide),mover.forcedMoveMode,unsigned(mover.forcedMovementFlags),unsigned(c.sprint),unsigned(c.coast),o.animationGroup};
 for(float f:{bank.speed,bank.heading,bank.worldX,bank.worldY,m.yawRate,horse.angle,p.motion.speed,p.motion.heading,p.motion.yawRate,p.params.topSpeed,p.params.reverseSpeed,p.params.acceleration,p.params.turnRateDegrees,p.params.runAnimationSpeed,p.params.runThreshold,p.params.sprintAnimationSpeed,p.params.sprintThreshold,p.params.canterAnimationSpeed,p.params.canterThreshold,p.params.pivotRateDegrees,p.params.turnAttackSeconds,p.params.turnReleaseSeconds,p.params.gallopTurnScale,p.params.gallopAnimationSpeed,p.params.gallopThreshold,c.forward,c.reverse,c.brake,c.steer,c.cap,c.sweepYaw,o.worldX,o.worldY,o.animationFrequency,o.pivot})out.push_back(bits(f));
 for(bool b:{p.motion.running,p.motion.sprinting,p.motion.cantering,p.motion.galloping})out.push_back(b);out.push_back(unsigned(p.motion.steerSide));return out;
}
void Prepare(unsigned i){
 bank={};s_playerSession.vehRefID=i%3?20+i:0;bank.vehicleID=0x400+i;bank.rideSource=i%3?4:1;bank.rideCruise=float(i%21)*.2f;
 bank.speed=float(int(i%80)-20)*7;bank.heading=float(int(i%61)-30)*.1f;bank.worldX=32;bank.worldY=-21;
 auto& s=bank.mountMotion;s.locomotionGroup=UInt8(i%240);s.running=i%2;s.sprinting=i%3==0;s.cantering=i%5==0;s.galloping=i%7==0;s.yawRate=float(int(i%101)-50);s.steerSide=int(i%3)-1;
 auto& c=bank.cfg;c.topSpeed=250+float(i%200);c.reverseMax=float(i%100);c.mountAccel=i%7?150:0;c.mountTurnRate=20+float(i%131);c.animSpeedBase=i%17?90:0;c.mountRunAnimSpeed=i%19?150:0;c.mountRunThreshold=i%23?130:0;c.mountSprintAnimSpeed=500;c.mountSprintThreshold=400;c.mountCanterAnimSpeed=300;c.mountCanterThreshold=i%5?250:0;c.mountGallopAnimSpeed=400;c.mountGallopThreshold=i%3?350:0;c.mountPivotRate=90;c.mountTurnAttack=i%2?.8f:0;c.mountTurnRelease=.5f;c.mountGallopTurnScale=.55f;c.mountSwimSpeed=i%7?80:0;
 mover.forcedMoveMode=i%2;mover.forcedMovementFlags=i%3?257:513;horse.actorMover=i%11?&mover:nullptr;horse.angle=-1;calls.clear();
}
void Middle(unsigned i,MountMotion::Plan& p,LivingMount::Input& c){
 //the real coordinator lets fall/racing/stamina adjust the local plan and input.
 if(i%3==0){p.motion.speed*=.7f;c.forward*=.5f;}if(i%5==0)p.params.topSpeed*=.6f;
 //the advance must read its live configuration after the intervening stages.
 if(i%7==0){bank.cfg.animSpeedBase*=.5f;bank.cfg.mountSwimSpeed*=.7f;}
 Event("middle");
}
int main(){
 for(unsigned i=0;i<24000;++i){
  bool ai=i%2,locked=i%5==0,coasts=i%3==0,swimming=false;float dt=.004f*float(i%31);if(i%97==0)dt=0;if(i%131==0)dt=-.01f;
  LivingMount::Input input={float(i%11)*.1f,float(i%7)*.1f,float(i%3)*.4f,float(int(i%11)-5)*.2f,i%3==0,i%7==0};input.cap=i%3?300:0;input.sweepYaw=i%5?0:30;
  Prepare(i);auto before=ai?Frozen::PrepareAi(locked,coasts):Frozen::PreparePlayer(locked,coasts);auto command=input;Frozen::Cap(command,i%3==0,i%7?1:0);Middle(i,before,command);auto motion=ai?Frozen::AdvanceAi(before,command,swimming,dt):Frozen::AdvancePlayer(before,command,swimming,dt);auto expected=Snapshot(before,command,motion);auto trace=calls;
  Prepare(i);auto after=ai?Bridge::PrepareAi(locked,coasts):Bridge::PreparePlayer(locked,coasts);command=input;Bridge::Cap(command,i%3==0,i%7?1:0);Middle(i,after,command);motion=ai?Bridge::AdvanceAi(after,command,swimming,dt):Bridge::AdvancePlayer(after,command,swimming,dt);
  if(expected!=Snapshot(after,command,motion)||trace!=calls){printf("FAIL motion %u\n",i);return 1;}
  auto& logged=HorseAnimTrace::frame.steering;
  assert(logged.captured && logged.steer==command.steer && logged.forward==command.forward);
  assert(logged.headingAfter==after.motion.heading && logged.turnCapacity==motion.turnCapacity);
  assert(logged.sweepYaw==command.sweepYaw && logged.attack==after.params.turnAttackSeconds);
  auto saved=bank.mountMotion;MountMotion::ResetGaits(bank.mountMotion,i%2?255:0);assert(bank.mountMotion.locomotionGroup==(i%2?255:0)&&!bank.mountMotion.running&&!bank.mountMotion.sprinting&&!bank.mountMotion.cantering&&!bank.mountMotion.galloping&&bank.mountMotion.yawRate==saved.yawRate&&bank.mountMotion.steerSide==saved.steerSide);
  MountMotion::ResetTurn(bank.mountMotion);assert(bank.mountMotion.yawRate==0&&bank.mountMotion.steerSide==0);bank.mountMotion=saved;MountMotion::Stop(bank.mountMotion);assert(bank.mountMotion.locomotionGroup==saved.locomotionGroup&&!bank.mountMotion.running&&!bank.mountMotion.sprinting&&!bank.mountMotion.cantering&&!bank.mountMotion.galloping&&bank.mountMotion.yawRate==0&&bank.mountMotion.steerSide==0);
 }
 for(float dt:{1/30.0f,1/60.0f,1/144.0f})for(bool sprint:{false,true}){
  Prepare(100);bank.speed=700;bank.cfg.mountSwimSpeed=120;bank.cfg.mountSwimSprint=true;bank.cfg.mountSwimSprintMult=1.5f;
  LivingMount::Input command{};command.forward=1;command.sprint=sprint;
  for(unsigned i=0;i<120;++i){
   auto plan=Bridge::PreparePlayer(false,false);
   auto motion=Bridge::AdvancePlayer(plan,command,true,dt);
   assert(bank.speed<=120*(sprint?1.5f:1)+.001f);
   assert(std::fabs(std::hypot(bank.worldX,bank.worldY)-std::fabs(bank.speed))<.001f);
   assert(motion.animationGroup==LivingMount::kIdleGroup);
   assert(!bank.mountMotion.running&&!bank.mountMotion.cantering&&!bank.mountMotion.galloping&&!bank.mountMotion.sprinting);
  }
 }
 for(float dt:{1/30.f,1/60.f,1/144.f}){
  Prepare(100);bank.speed=0;bank.heading=.7f;bank.mountMotion={};
  LivingMount::Input command{};command.brake=1;
  auto plan=Bridge::PreparePlayer(false,false);
  auto motion=Bridge::AdvancePlayer(plan,command,false,dt,true);
  assert(motion.animationGroup==LivingMount::kForwardGroup&&motion.animationFrequency==1&&motion.pivot==0);
  assert(bank.speed==0&&bank.heading==.7f&&bank.worldX==0&&bank.worldY==0);
  assert(bank.mountMotion.locomotionGroup==LivingMount::kForwardGroup);
 }
 puts("MountMotion: 24000 exact land state/native-order replays plus water cap/publication contracts passed");
}
'''
cpp=WORK/'motion.cpp';cpp.write_text(fixture)
for name,flags in ([] if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]):
 exe=WORK/name;subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
if args.native:
 def win(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
 for name,flags in [('win32',['/O2','/fp:precise']),('win32_rtc',['/Od','/RTC1'])]:
  exe=WORK/(name+'.exe');bat=WORK/(name+'.bat');cmd=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+win(ROOT),win(cpp),'/Fe:'+win(exe)])
  bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+cmd+'\nexit /b %errorlevel%\n');subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=WORK,check=True);subprocess.run([str(exe)],check=True)
