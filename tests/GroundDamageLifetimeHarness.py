#!/usr/bin/env python3
"""Replay the real damage/continuation functions, crash tail and outer frame dispatchers."""
from pathlib import Path
from SuspensionFixtureSchema import legacy_bank_schema
import argparse, importlib.util, os, subprocess, tempfile
from seated_rider_names import modernise
ROOT=Path(__file__).resolve().parents[1]
BASE='9fd30dedd763c8684c789d0a425f30888fa287d2'
parser=argparse.ArgumentParser();parser.add_argument('--native',action='store_true');parser.add_argument('--baseline',action='store_true');parser.add_argument('--source',type=Path,default=ROOT/'Drivables.cpp');args=parser.parse_args()
def block(source,signature):
 start=source.index(signature);end=source.index('{',start)+1;depth=1
 while depth:depth+=(source[end]=='{')-(source[end]=='}');end+=1
 return source[start:end]
source=modernise(subprocess.check_output(['git','show',BASE+':Drivables.cpp'],cwd=ROOT,text=True)) if args.baseline else args.source.read_text()
source = legacy_bank_schema(source, ('drivetrain', 'planarMotion', 'chassisPresentation'))
if not args.baseline and 'static bool DamageVehicle(' not in source:
 spec=importlib.util.spec_from_file_location('damage_fix',ROOT/'build/core_to_5000/integrate_damage_continuation.py');mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod);source=mod.project(source)
fixed='static bool DamageVehicle(' in source
continuation=block(source,'RideContinuation::Token RideContinuation::Capture(')+'\n'+block(source,'bool RideContinuation::Current(')
damage=block(source,'static bool DamageVehicle(' if fixed else 'static void DamageVehicle(')
blowout=block((ROOT/'drivables/Tyres.cpp').read_text(),'float BlowoutChance(')
landing=block(source,'static VehicleStepLanding AdvanceVehicleStepLanding(')
#The pre-contact calculation is outside this lifetime regression. Its exact crash tail is compiled.
crash=landing[landing.index('\t\tif (s_fCollTimer > 0)'):landing.index('\n\t\tBodyHeaveRuntime::Advance(')]
step=block(source,'static bool VehicleStep(' if fixed else 'static void VehicleStep(')
passive=block(source,'bool UpdatePassiveVehiclePhysics(')
physics=block(source,'static bool AdvanceDrivingPhysics(')
update=block(source,'static void UpdateDriving(float dt)')
assert ('if (!VehicleStep(veh, pc, dt, throttle, serviceBrake, handbrake, boost, steer)) return false;' in physics)==fixed
assert ('else if (!VehicleStep(veh, PlayerCharacter::GetSingleton(), dt, 0, 0, 0, false, 0)) return false;' in passive)==fixed
assert 'if (!AdvanceDrivingPhysics(frame, controls, bailout)) return;' in update
fixture=r'''
#include <cassert>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include "internal/base_defs.h"
#else
using UInt32=unsigned long;using UInt8=unsigned char;
#endif
#include "drivables/Config.h"
#include "drivables/RideContinuation.h"
#include "drivables/RideControlsPolicy.h"
#include "drivables/RiderFitness.h"
#include "drivables/VehicleFuelPolicy.h"
#include "dynamics/LandingDamage.h"
struct NiVector3{float x=0,y=0,z=0;};
#include "drivables/CarCrushClimb.h"
struct AnimData{};struct BaseProcess {AnimData* anim=nullptr;AnimData* GetAnimData(){return anim;}};
struct TESObjectREFR {UInt32 refID=77;NiVector3 position;void* parentCell=nullptr;bool actor=true;bool IsActor(){return actor;}};
std::function<void()> onDamage;unsigned stale=0;bool invalidated=false;std::vector<unsigned>calls;
void Note(unsigned x){if(invalidated)++stale;calls.push_back(x);}
struct Actor:TESObjectREFR {BaseProcess* baseProcess=nullptr;void DamageHealthAndFatigue(float,float,Actor*){Note(1);if(onDamage)onDamage();}};
struct PlayerCharacter:Actor{AnimData* animData1stPerson=nullptr;static PlayerCharacter* GetSingleton();};PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
Actor vehicle,replacement;TESObjectREFR* resolved=&vehicle;TESObjectREFR* LookupForm(UInt32 id){return resolved&&resolved->refID==id?resolved:nullptr;}
namespace Drivables {
namespace Hints { inline void Used(const char*) {} }
struct Bank {Config cfg;bool driving=true,driveActive=true,passiveMotion=false,aiDriving=false;UInt32 vehRefID=77;int hoodDamage=0;float deckSlideTime=0;int deckRide=0;struct{bool fWheelGnd[4]={true,true,true,true};}springs;int flight=0;bool flightAuthority=false,flightCmdValid=false;struct{struct{bool dismountAudioStarted=false;}frame;}audio;};
Bank bank,otherBank,s_playerSession;Bank* s_cur=&bank;unsigned s_cycleAPGeneration=0;
#define s_cfg (s_cur->cfg)
#define s_driving (s_cur->driving)
#define s_driveActive (s_cur->driveActive)
#define s_aiDriving (s_cur->aiDriving)
#define s_vehRefID (s_cur->vehRefID)
TESObjectREFR* ResolveVehicleRef(UInt32 id=s_vehRefID){return LookupForm(id);}
float s_fCollTimer=0,s_fCollVel=20,s_fCollEnergyKJ=0;bool s_fCollTumble=false;
Config s_cfgGlobal;
struct{float spent=0;}s_tumbleDamage;constexpr float kTumbleDamageBudgetFraction=.5f;float s_fvWX=0,s_fvWY=0;
namespace OneBody{bool IsHull(UInt32){return true;}void Damage(UInt32,float,bool){Note(2);}float Health(UInt32){return 100;}}
float VehicleBaseHealth(TESObjectREFR*){return 100;}float VehicleHealthPct(TESObjectREFR*){Note(37);return 100;}
namespace DrivingDynamics{template<class T>float AuthorizeTumbleDamage(T&,float,float x,float){return x;}}
void EngineCut(const char*){Note(3);}void TryPopTyre(float){Note(4);}void ShatterGlass(TESObjectREFR*,const char*){Note(5);}void CrashLamps(TESObjectREFR*,float,bool,bool){Note(6);}
BLOWOUT
namespace Records{void Crash(float,float){Note(52);}}
namespace HoodDamage{void Crash(int&,TESObjectREFR*,UInt32,float,float,float){Note(7);}}
namespace VehicleImpact{bool Enabled(){return false;}void FrameBegin(float){Note(30);}void FramePresent(){Note(31);}}
void PlayOneShot(const char*){Note(8);}void Log(const char*,...){Note(9);}
CONTINUATION
DAMAGE
struct VehicleStepContext{TESObjectREFR* vehicle;PlayerCharacter* player;Actor* actor;const Config& config;float dt;UInt32 filterInfo;};
struct VehicleStepControls{float throttle,serviceBrake,handbrake,steerInput;bool boost;};
struct VehicleStepMotion{float verticalSpeed=0;};struct VehicleStepLean{float roll=0;};struct VehicleStepGeometry{};struct VehicleStepSupport{};
LANDING_RECORD
struct Drive {bool tyreContact=false,selfRightingAttitude=false,stabilizedAttitude=false,balanceSteering=false,rolloverActive=false,tyreSurfaceFx=false;float inclineAngle=0;int dp=0;};
Drive PrepareVehicleStepDynamics(VehicleStepContext&,VehicleStepControls&,VehicleStepMotion&,VehicleStepLean&){Note(10);return {};}
bool abortCollision=false;
bool ResolveVehicleStepCollisions(VehicleStepContext&,VehicleStepMotion&,bool,float,float&){Note(11);if(abortCollision){invalidated=true;return false;}return true;}void SampleVehicleStepSupport(VehicleStepContext&,float,bool,VehicleStepGeometry&,VehicleStepSupport&){Note(12);}
static VehicleStepLanding AdvanceVehicleStepLanding(const VehicleStepContext& context,const VehicleStepGeometry&,VehicleStepSupport&,VehicleStepMotion&,bool,bool,float){
 TESObjectREFR* veh=context.vehicle;float dt=context.dt;LandingDamage::Result landingDamage{false,20,80,.8f};
 CRASH
 Note(13);return {true,4,5};
}
bool abortFollower=false;
struct Modes{bool a,b,c;};struct Pose{bool continuation=true;};Pose ApplyVehicleStepPose(const VehicleStepContext&,const VehicleStepGeometry&,VehicleStepSupport&,VehicleStepMotion&,int,bool,Modes,VehicleStepLean&){Note(14);if(abortFollower){invalidated=true;return {false};}return {};}
void PresentVehicleStepWheels(const VehicleStepContext&,VehicleStepMotion&,VehicleStepSupport&,Pose&,bool,bool,bool){Note(15);}
void FinishVehicleStep(const VehicleStepContext&,const VehicleStepControls&,VehicleStepMotion&,Drive&,VehicleStepSupport&,VehicleStepLanding&,Pose&,VehicleStepLean&){Note(16);}
namespace Plane{struct Result{float damage=.2f,speed=8;bool cutEngine=false;};Result Step(TESObjectREFR*,float,float){Note(17);return {};}bool EnginesFailed(UInt32){return false;}}
bool StepBoat(TESObjectREFR*,float,float,float){Note(18);if(abortFollower){invalidated=true;return false;}return true;}bool s_engineOn=false;float s_engStartTimer=0;
float s_speed=0;bool s_airborne=false;::RiderFitness::Factors s_riderStep;
namespace RiderFitness {
 ::RiderFitness::Factors Evaluate(Actor*,TESObjectREFR*,const Config&){Note(53);return {};}
 void ScaleConfig(Config&,const ::RiderFitness::Factors&){Note(54);}
}
namespace CarCrushClimb{bool Begin(TESObjectREFR*,const Config&,const Input&){Note(55);return true;}}
bool HkDrainBumpCandidate(TESObjectREFR*,const Config&,const CarCrushClimb::Input&,float){Note(56);return true;}
STEP
struct DriveActions{};DriveActions s_actions;bool s_handbrake=false;bool HkFramePrep(TESObjectREFR*,float){return true;}void UpdateHkRollover(float){};bool HkActive(){return true;}
struct{float fwdX=1,fwdY=0,upDot=1;}s_hkFrame;float s_wheelAng=0,s_rearWheelAng=0,s_hkTelem=0,s_fVertVel=0;
struct{struct{float wheelOmega=0;}patch[4];float left=0,forward=0,yawRate=0,contactAccelerationLat=0;int direction=0;}s_dynamics;
struct hkpRigidBody{struct{struct{struct{NiVector3 translation;}transform;}motionState;unsigned type=0;}motion;};hkpRigidBody body;void*s_hkBody=&body;
void HkPoseVehicle(TESObjectREFR*){Note(19);}UInt8* GetVehicleNode(TESObjectREFR*){return nullptr;}struct SuspensionWheelVisualFrame{};void PoseSuspensionWheels(UInt8*,const float*,SuspensionWheelVisualFrame&){}
constexpr float kGameUnitsPerHavok=7;constexpr unsigned kRunOver_RagdollOnly=1,kRunOver_Damage=2;void UpdateRunOver(TESObjectREFR*,float,unsigned){Note(20);}
PASSIVE
struct DrivingFrame{float dt;PlayerCharacter*player=nullptr;TESObjectREFR*vehicle=nullptr;};struct BailoutSnapshot{};struct DrivingBailoutFrame{BailoutSnapshot snapshot;bool armed=false,hopperCrash=false;};
BailoutSnapshot CaptureBailout(TESObjectREFR*){return {};}bool s_rollover=false;struct{bool active=false;}s_hkRollover;
bool UpdateRotorcraftContact(TESObjectREFR*,float){return true;}void ObserveManualRecovery(TESObjectREFR*,float){Note(21);}
namespace DeckRideRuntime {template<class Dynamics>void AdvanceSlide(int&,const Dynamics&,float,bool&){Note(51);}}
namespace RearLampPolicy{unsigned Select(float,float,int,bool){return 0;}}void UpdateRearLamps(TESObjectREFR*,unsigned){Note(22);}
float s_hopperLaunchMS=0;int s_hopperBounce=0;namespace HopperDynamics{void Land(int&) {}}bool s_impactBailoutPending=false,s_balanceBailoutPending=false;
struct{bool Advance(float,float,float,bool,float,float,float,float){return false;}}s_riderBalance;
namespace DeckGrindRuntime{bool Active(){return false;}}
namespace DashboardRuntime{struct Frame{const Config&cfg;int flight;UInt32 id;float speed,rpm,heading,throttle;unsigned gear;bool mounted,engine,starting,stowed,boost,blocked,authority,valid;float missile,turretYaw,gunReload;};void Update(TESObjectREFR*,float,const Frame&){Note(23);}}
float s_rpm=800,s_heading=0,s_missileTimer=0;unsigned s_gear=1,s_mountPhase=0;bool s_gunStowed=false,s_boostBlocked=false,s_fuelWarned=false;
namespace DrivingWeapons {bool Stowed(){return s_gunStowed;}float MissileCooldown(){return s_missileTimer;}}
namespace TankTurret{float MissileCooldown(){Note(57);return 0;}float Yaw(){Note(58);return 0;}float ReloadFraction(const Config&){Note(59);return 1;}}
void HideDashboard(){Note(24);}struct VehPersist{float fuel=10;}persist;VehPersist& Persist(UInt32,const Config&){return persist;}
void CornerMessage(const char*){Note(25);}void UpdateVehicleAudio(float,float,float,bool){Note(26);}void UpdateBicycleAudio(float,float,float){Note(26);}void UpdateBicycleLife(float,float){Note(27);}void UpdateGearAudio(float){Note(28);}
namespace ConfigMenu{bool IsOpen(){return false;}}bool KeyHeld(unsigned){return false;}
namespace RideControls{bool Held(Action action){assert(action==Action::Horn);return KeyHeld(s_cfg.keyHorn);}}bool SoundDisabled(const char*){return true;}void NotifySeatedRiderHorn(){}
namespace Siren{bool Toggle(TESObjectREFR*,const char*,float=0){return false;}void Update(TESObjectREFR*,float){}}
namespace HornReactions{void OnHorn(TESObjectREFR*,PlayerCharacter*,const Config&){}}
namespace RideMischief{void OnHornBlast(const NiVector3&,void*,float){}}
namespace Repulsor{bool Fire(TESObjectREFR*,PlayerCharacter*,const Config&){return false;}}
void PlayAttachedVehicleSound(const char*,float=1){}void TriggerCameraShake(float,float,float,float){}
namespace VehicleHorn{bool Press(UInt32,const char*,const char*,float=0){return false;}bool Looping(){return false;}void Release(){}}
namespace KitHorn{const char* Blast(UInt32,const char* own){return own;}const char* Loop(UInt32,const char* own){return own;}}
bool s_prevSirenKey=false,s_prevRepulsorKey=false;
PHYSICS
bool PrepareDrivingFrame(DrivingFrame&f){f.player=&player;f.vehicle=resolved;return true;}bool AdvanceDrivingTransitions(DrivingFrame&){return true;}bool ProduceDrivingControls(DrivingFrame&,VehicleStepControls&c){c={};return true;}
bool UpdateDrivingWeapons(DrivingFrame&){Note(40);return true;}float UpdateDrivingCamera(DrivingFrame&){Note(41);return 0;}bool UpdateDrivingActions(DrivingFrame&,const VehicleStepControls&){Note(42);return true;}
bool PresentDrivingRider(DrivingFrame&,float){Note(43);return true;}void FinishDrivingFrame(DrivingFrame&,DrivingBailoutFrame&){Note(44);}
namespace HordeBoundary{bool Apply(unsigned,hkpRigidBody*,const NiVector3&,float,float){Note(60);return false;}}
float s_hkImpScale=1;bool s_hkImpulsedThisFrame=false,s_hkPrevCmdValid=false;
UPDATE
}
int main(){using namespace Drivables;unsigned failed=0,episodes=0;AnimData a,b;BaseProcess p,q;p.anim=&a;q.anim=&a;
 for(unsigned outer=0;outer<3;++outer)for(unsigned mode=0;mode<9;++mode)for(unsigned ai=0;ai<2;++ai){
  s_cur=&bank;bank=Bank();otherBank=Bank();s_playerSession=Bank();bank.cfg.fixedWing=outer==2;bank.cfg.crashDamageMult=1;bank.aiDriving=ai;bank.passiveMotion=outer==1;vehicle=Actor();vehicle.baseProcess=&p;p.anim=&a;resolved=&vehicle;++s_cycleAPGeneration;stale=0;invalidated=false;calls.clear();s_fCollVel=20;s_fCollTimer=0;s_fCollEnergyKJ=2;s_fCollTumble=false;
  onDamage=[&](){switch(mode){case 1:bank.driving=false;break;case 2:s_cur=&otherBank;break;case 3:++s_cycleAPGeneration;break;case 4:resolved=&replacement;break;case 5:resolved=nullptr;break;case 6:vehicle.baseProcess=&q;break;case 7:p.anim=&b;break;case 8:bank.cfg.gripSoft=.2f;return;default:return;}invalidated=true;};
  if(outer==1)UpdatePassiveVehiclePhysics(&vehicle,.02f);else UpdateDriving(.02f);
  bool stop=mode>0&&mode<8;if(stop&&stale)++failed;assert(!calls.empty());if(!stop)assert(stale==0);
  if(stop&&FIXED)assert(stale==0);++episodes;
 }
 assert(failed==(FIXED?0:42));std::printf("%s damage callback: %u episodes, %u unsafe baseline continuations; actor/ref/process/animation/session invalidation, normal/passive/plane dispatch\n",FIXED?"PASS":"EXPECTED BASELINE FAILURE",episodes,failed);
 onDamage={};invalidated=false;calls.clear();vehicle.actor=false;s_cur=&bank;bank=Bank();resolved=&vehicle;UpdateDriving(.02f);assert(!calls.empty());
 if(FIXED)for(bool passive:{false,true})for(bool boat:{false,true}){
  onDamage={};invalidated=false;stale=0;calls.clear();abortFollower=true;s_cur=&bank;bank=Bank();bank.passiveMotion=passive;bank.cfg.boat=boat;
  vehicle=Actor();vehicle.baseProcess=&p;p.anim=&a;resolved=&vehicle;s_fCollVel=s_fCollTimer=s_fCollEnergyKJ=0;
  if(passive)assert(!UpdatePassiveVehiclePhysics(&vehicle,.02f));else UpdateDriving(.02f);
  assert(invalidated&&stale==0&&!calls.empty()&&calls.back()==(boat?18u:14u));abortFollower=false;
 }
 if(FIXED)std::puts("PASS four follower-stage failures stop complete active/passive ground/boat caller chains");
 if(IMPACT_FIXED)for(bool passive:{false,true}){
  onDamage={};invalidated=false;stale=0;calls.clear();abortCollision=true;s_cur=&bank;bank=Bank();bank.passiveMotion=passive;
  vehicle=Actor();vehicle.baseProcess=&p;p.anim=&a;resolved=&vehicle;s_fCollVel=s_fCollTimer=s_fCollEnergyKJ=0;
  if(passive)assert(!UpdatePassiveVehiclePhysics(&vehicle,.02f));else UpdateDriving(.02f);
  assert(invalidated&&stale==0&&!calls.empty()&&calls.back()==11);abortCollision=false;
 }
 if(IMPACT_FIXED)std::puts("PASS collision-stage failure stops complete active/passive caller chains");
}
'''
fixture=fixture.replace('IMPACT_FIXED','1' if 'if (!ResolveVehicleStepCollisions(' in source else '0')
for key,value in [('CONTINUATION',continuation),('DAMAGE',damage),('BLOWOUT',blowout),('LANDING_RECORD',block(source,'struct VehicleStepLanding')+';'),('CRASH',crash),('STEP',step),('PASSIVE',passive),('PHYSICS',physics),('UPDATE',update),('FIXED','1' if fixed else '0')]:fixture=fixture.replace(key,value)
work=ROOT/'build/core_to_5000/damage_continuation';work.mkdir(parents=True,exist_ok=True)
with tempfile.TemporaryDirectory(prefix='replay-',dir=work if args.native else None) as tmp:
 cpp=Path(tmp)/'replay.cpp';cpp.write_text(fixture);(work/'replay.cpp').write_text(fixture)
 for name,flags in [] if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
  exe=Path(tmp)/name;subprocess.run([os.environ.get('CXX','g++'),'-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
 if args.native:
  def windows(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
  for name,flags in [('win32',['/O2']),('win32_rtc',['/Od','/RTC1'])]:
   exe=Path(tmp)/(name+'.exe');bat=Path(tmp)/(name+'.bat');command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+windows(ROOT),windows(cpp),'/Fe:'+windows(exe)])
   bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n');subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',windows(bat)],cwd=tmp,check=True);subprocess.run([str(exe)],check=True)
