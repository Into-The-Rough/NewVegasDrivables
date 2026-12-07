#!/usr/bin/env python3
"""Complete deck owner and actual coordinator slices against frozen production behavior."""
from pathlib import Path
import argparse,importlib.util,os,re,subprocess,tempfile
ROOT=Path(__file__).resolve().parents[1]
BASE='9fd30dedd763c8684c789d0a425f30888fa287d2'
parser=argparse.ArgumentParser();parser.add_argument('--native',action='store_true');args=parser.parse_args()
def block(text,marker):
 start=text.index(marker);end=text.index('{',start)+1;depth=1
 while depth:depth+=(text[end]=='{')-(text[end]=='}');end+=1
 return text[start:end]
old=subprocess.check_output(['git','show',BASE+':Drivables.cpp'],cwd=ROOT,text=True)
core=(ROOT/'Drivables.cpp').read_text()
if 'DeckRideRuntime::Advance(' not in core:
 spec=importlib.util.spec_from_file_location('deck_integration',ROOT/'build/core_to_5000/integrate_deck_ride.py');mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod);_,changed=mod.prepare();core=changed['Drivables.cpp']
def slices(text):
 prepare=block(text,'static VehicleStepDrive PrepareVehicleStepDynamics(')
 motion=prepare[prepare.index('\t\tfloat deckAccel = 0;'):prepare.index('\t\tauto bodyMotion = PlanarMotionRuntime::Advance(')]
 landing=block(text,'static VehicleStepLanding AdvanceVehicleStepLanding(')
 marker='if (landedThisFrame && s_cfg.deckPropulsion && !s_aiDriving && s_hkRoot)'
 start=landing.index(marker)
 grade=block(landing,marker)
 return '\n'.join(['Motion Move(Actor* actor,float dt,float throttle,float serviceBrake,float handbrake,float inclineAccX,bool boost,bool dynamicsOk,float velX,float velY,float weaponAccel){const Config& c=s_cfg;Actor* veh=actor;',motion,'return {bodyForward,bodyLeft};}',
 'void Land(bool landedThisFrame){'+grade+'}'])
def migrate(text):
 for old,new in [('deck','motion'),('deckFlipTime','flipTime'),('deckManualTime','manualTime')]:text=re.sub(r'\bs_cur->'+old+r'\b','s_cur->deckRide.'+new,text)
 text=text.replace('s_surface','s_cur->wheelSurfaceRuntime.surface')
 back='dp, throttle > 0.05f, boost,';assert text.count(back)<=1
 #the frozen baseline has no back key
 text=text.replace(back,'dp, throttle > 0.05f, false, boost,')
 text=text.replace('s_cur->deckRide.motion.velocity *= 0.72f;', 's_cur->deckRide.motion.velocity *= 0.72f; s_cur->deckRide.motion.sketchyLanding = true;')
 return text.replace('((UInt32(__thiscall*)(UInt8*))kAddr_CharCtrlState)(cc)','ThisCall<UInt32>(0x5C0880,(bhkCharacterController*)cc)')
legacy=migrate(slices(old));adapter=slices(core)
projection=block(core,'if (c.deckPropulsion && contactEvent == DrivingDynamics::kLandingContactCandidate')
owner=(ROOT/'drivables/DeckRideRuntime.cpp').read_text();assert 'CoreState' not in owner and 's_cur' not in owner
owner='\n'.join(line for line in owner.splitlines() if not line.startswith('#include'))
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include "internal/base_defs.h"
#endif
#include "drivables/DeckRideRuntime.h"
#include "drivables/SuspensionAudioApi.h"
struct Actor{bool hasController=true;};
struct bhkCharacterController {unsigned char prefix[0x480]={};struct{UInt32 supportedState=0;}surfaceInfo;UInt32 state=0;};
bhkCharacterController controller;
struct NiAVObject {struct{struct{float cr[3][3]={};}rotate;}m_transformWorld;};
struct Motion{float forward,left;};
namespace Drivables {
struct Bank {Config cfg;DeckRideRuntime::State deckRide;DrivingDynamics::State dynamics;struct{UInt8 surface=0;}wheelSurfaceRuntime;bool airborne=false,rollover=false,aiDriving=false,balanceBailout=false,impactBailout=false;float fall=0;NiAVObject* root=nullptr;};
Bank banks[2][3];Bank* s_cur=nullptr;
#define s_cfg (s_cur->cfg)
#define s_dynamics (s_cur->dynamics)
#define s_airborne (s_cur->airborne)
#define s_rollover (s_cur->rollover)
#define s_aiDriving (s_cur->aiDriving)
#define s_hkRoot (s_cur->root)
#define s_fVertVel (s_cur->fall)
#define s_balanceBailoutPending (s_cur->balanceBailout)
#define s_impactBailoutPending (s_cur->impactBailout)
struct {float vertical=0;} s_landImpact;
struct NiVector3 {float x,y,z;};
namespace SupportRide {bool engaged=true,touching=true;NiVector3 normal{0,-.6f,.8f};
bool Engaged(){return engaged;}bool Touching(){return touching;}void QueryUp(NiVector3& out){out=normal;}
float alignment=-2;float Up(float worldUp){return alignment == -2 ? worldUp : alignment;}}
namespace DeckTricksRuntime {float up=0,impact=0;void Landed(float u,float i){up=u;impact=i;}}
std::vector<std::string> records;unsigned tick=0,telemetry=0,manual=0,bad=0,sketch=0,shakes=0,thuds=0;bool allowMutation=false;
void Note(const char* tag){char buf[256];std::snprintf(buf,sizeof(buf),"%s|%.9g|%.9g|%.9g|%d|%d",tag,s_cur->deckRide.motion.velocity,s_cur->deckRide.manualTime,s_dynamics.forward,s_balanceBailoutPending,s_impactBailoutPending);records.emplace_back(buf);}
UInt8* GetCharCtrl(Actor* actor){Note("controller");return actor->hasController?(UInt8*)&controller:nullptr;}
void TriggerCameraShake(float m,float t,float p,float r){assert(m==.6f&&t==.30f&&p==-.6f&&r==0);Note("shake");++shakes;if(allowMutation)s_cur->deckRide.motion.velocity+=.15f;}
void PlaySuspensionThud(float volume,SuspensionSoundKind kind){assert(volume==.85f&&kind==kSuspension_Landing);Note("thud");++thuds;if(allowMutation)s_cur->deckRide.manualTime+=.02f;}
}
template<class T>T ThisCall(unsigned address,bhkCharacterController* cc){assert(address==0x5C0880);return(T)cc->state;}
void Log(const char* fmt,...){using namespace Drivables;char buf[1024];va_list ap;va_start(ap,fmt);vsnprintf(buf,sizeof(buf),fmt,ap);va_end(ap);records.emplace_back(buf);Note("log-state");if(std::strstr(fmt,"deck: v")){++telemetry;if(allowMutation){s_cfg.wheelRadF=.09f;s_cfg.wheelRadR=.14f;s_dynamics.patch[2].velocityLong+=.4f;}}if(std::strstr(fmt,"manual overheld"))++manual;if(std::strstr(fmt,"bad landing"))++bad;if(std::strstr(fmt,"sketchy landing"))++sketch;}
namespace Drivables::CarCrushClimb {bool Supports(const Config& c){return c.monsterTruck||c.tracked;}float LongitudinalSpeed(Actor*){assert(false);return 0;}}
namespace Drivables::DeckGrindRuntime {bool Active(){return false;}}
namespace Drivables::DeckSlopeRuntime {float Grade(){return 0;}bool Turning(){return false;}}
namespace Drivables::Legacy {static float s_deckTelem=0;LEGACY}
OWNER
namespace Drivables::Actual {ADAPTER
float ContactSpeed(const Config& c,DrivingDynamics::LandingContactEvent contactEvent,float s_trueWX,float s_trueWY,float vzMS){
 float landingVz=vzMS;PROJECTION
 return landingVz;
}}
void Same(float a,float b){assert(a==b||(std::isnan(a)&&std::isnan(b)));}
void Compare(const Drivables::Bank& a,const Drivables::Bank& b){
 Same(a.deckRide.motion.velocity,b.deckRide.motion.velocity);Same(a.deckRide.motion.kickPhase,b.deckRide.motion.kickPhase);assert(a.deckRide.motion.kickActive==b.deckRide.motion.kickActive);
 Same(a.deckRide.flipTime,b.deckRide.flipTime);Same(a.deckRide.manualTime,b.deckRide.manualTime);
 Same(a.dynamics.forward,b.dynamics.forward);Same(a.dynamics.left,b.dynamics.left);for(unsigned w=0;w<4;++w){Same(a.dynamics.patch[w].wheelOmega,b.dynamics.patch[w].wheelOmega);Same(a.dynamics.patch[w].velocityLong,b.dynamics.patch[w].velocityLong);}assert(a.balanceBailout==b.balanceBailout&&a.impactBailout==b.impactBailout);Same(a.cfg.wheelRadF,b.cfg.wheelRadF);Same(a.cfg.wheelRadR,b.cfg.wheelRadR);
}
int main(){using namespace Drivables;Actor actor;NiAVObject root;unsigned calls=0;float dts[]={1.f/30,1.f/60,1.f/144,0,-.01f};
 assert(DeckRideRuntime::State{}.motion.kickPhase==-1&&DeckRideRuntime::State{}.flipTime==0&&DeckRideRuntime::State{}.manualTime==0);
 for(tick=0;tick<12000;++tick){unsigned slot=(tick/29)%3;allowMutation=tick%3==0;actor.hasController=tick%7!=0;controller.state=tick%12;controller.surfaceInfo.supportedState=tick%3;
  float dt=dts[(tick/701)%5];float throttle=tick%31>4?.8f:0,brake=tick%47>40?.7f:0,handbrake=tick%73<65?1.f:0;bool boost=tick%97<30,valid=tick%211!=0;float grade=(int(tick%33)-16)*.15f;root.m_transformWorld.rotate.cr[2][2]=tick%3==0?.74f:(tick%3==1?.85f:.96f);
  if(tick%251==0){for(unsigned side=0;side<2;++side)banks[side][slot]=banks[side][(slot+1)%3];}
  if(tick%997==0){for(unsigned side=0;side<2;++side)banks[side][slot]=Bank{};}
  std::vector<std::string> expected;Motion motion[2];
  for(unsigned side=0;side<2;++side){s_cur=&banks[side][slot];Config& c=s_cfg;c.deckPropulsion=tick%257!=0;c.riddenMass=80.f+tick%30;c.kickForce=600.f+tick%41;c.kickTopSpeed=11;c.kickDriveTime=.3f;c.kickCadence=.85f;c.kickSprintScale=1.6f;c.deckDrag=.46f;c.deckRollingHard=12;c.deckRollingSoft=60;c.deckBrake=320;c.wheelRadF=tick%101==0?.01f:.12f;c.wheelRadR=tick%103==0?-.01f:.15f;
   s_airborne=tick%101<4;s_rollover=tick%103==0;s_aiDriving=tick%107==0;s_cur->wheelSurfaceRuntime.surface=tick%4;s_cur->fall=tick%5==0?-12.1f:(tick%5==1?-9.f:4.f);s_landImpact.vertical=std::fabs(s_cur->fall);s_hkRoot=tick%13==0?nullptr:&root;s_balanceBailoutPending=s_impactBailoutPending=false;
   if(tick%83==0)s_cur->deckRide.flipTime=.45f;
   if(tick%67==0)s_cur->deckRide.manualTime=2.499f;
   s_dynamics.forward=5.f+(int(tick%9)-4)*.1f;s_dynamics.left=tick%5==0?2.4f:3.2f;for(unsigned w=0;w<4;++w){s_dynamics.patch[w].velocityLong=s_dynamics.forward+w*.2f;s_dynamics.patch[w].wheelOmega=33+w;}
   records.clear();if(side==0){motion[side]=Legacy::Move(tick%11==0?nullptr:&actor,dt,throttle,brake,handbrake,grade,boost,valid,4.f,2.f,-.1f);Legacy::Land(tick%4==0);}else{motion[side]=Actual::Move(tick%11==0?nullptr:&actor,dt,throttle,brake,handbrake,grade,boost,valid,4.f,2.f,-.1f);Actual::Land(tick%4==0);}
   if(side==0)expected=records;else assert(records==expected);calls+=unsigned(records.size());
  }
  Compare(banks[0][slot],banks[1][slot]);Same(motion[0].forward,motion[1].forward);Same(motion[0].left,motion[1].left);Same(Legacy::s_deckTelem,DeckRideRuntime::s_telemetry);
 }
 assert(telemetry>100&&manual>20&&bad>100&&sketch>100&&shakes==thuds&&shakes>100);
 {s_cur=&banks[0][0];DeckRideRuntime::State rail;rail.motion.velocity=6;rail.motion.kickPhase=.2f;rail.manualTime=1;DrivingDynamics::State d;d.forward=.4f;d.left=5;Config c=s_cfg;bool balance=false;
  float accel=DeckRideRuntime::Advance(rail,d,c,nullptr,{1.f/60,1,0,1,-3,true,false,0,true},balance);
  assert(accel==0&&rail.motion.velocity==.4f&&d.forward==.4f&&rail.motion.kickPhase==-1&&!rail.motion.kickActive&&rail.manualTime==0&&rail.grinding&&!balance);
  d.forward=5;
  DeckRideRuntime::Advance(rail,d,c,nullptr,{1.f/60,0,0,0,0,false,false,0,false},balance);
  assert(!rail.grinding&&std::fabs(rail.motion.velocity-5)<.1f);}
 {s_cur=&banks[0][0];s_cur->cfg.deckPropulsion=true;s_cur->aiDriving=false;s_cur->root=&root;
  root.m_transformWorld.rotate.cr[2][2]=.80f;s_cur->fall=-11;s_landImpact.vertical=.7f;SupportRide::alignment=1;
  auto event=DrivingDynamics::kLandingContactCandidate;
  assert(std::fabs(Actual::ContactSpeed(s_cfg,event,0,8,6))<.00001f);
  assert(std::fabs(Actual::ContactSpeed(s_cfg,event,0,11,2)+5)<.00001f);
  SupportRide::touching=false;assert(Actual::ContactSpeed(s_cfg,event,0,11,2)==2);SupportRide::touching=true;
  unsigned shaken=shakes; s_impactBailoutPending=false;Actual::Land(true);
  assert(!s_impactBailoutPending && shakes==shaken && DeckTricksRuntime::up==1 && DeckTricksRuntime::impact==.7f);
  SupportRide::alignment=.68f;Actual::Land(true);assert(s_impactBailoutPending && DeckTricksRuntime::up==.68f);}
 printf("PASS deck runtime: 12000 frames, %u ordered records, %u telemetry, %u manual, %u bad and %u sketchy landings; exact bank copies/shared cadence/live wheel reads, a rail holds the model\n",calls,telemetry,manual,bad,sketch);
}
'''
for key,value in [('LEGACY',legacy),('OWNER',owner),('ADAPTER',adapter),('PROJECTION',projection)]:fixture=fixture.replace(key,value)
work=ROOT/'build/core_to_5000/deck_ride';work.mkdir(parents=True,exist_ok=True);(work/'replay.cpp').write_text(fixture)
with tempfile.TemporaryDirectory(prefix='replay-',dir=work if args.native else None) as tmp:
 cpp=Path(tmp)/'replay.cpp';cpp.write_text(fixture)
 for name,flags in [] if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
  exe=Path(tmp)/name;subprocess.run([os.environ.get('CXX','g++'),'-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
 if args.native:
  def windows(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
  for name,flags in [('win32',['/O2']),('win32_rtc',['/Od','/RTC1'])]:
   exe=Path(tmp)/(name+'.exe');bat=Path(tmp)/(name+'.bat');command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+windows(ROOT),windows(cpp),'/Fe:'+windows(exe)])
   bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n');subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',windows(bat)],cwd=tmp,check=True);subprocess.run([str(exe)],check=True)
