"""Exercise production AP spending and player/NPC sprint animation signals."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root=Path(__file__).resolve().parents[1]
core=(root/'Drivables.cpp').read_text()

def function(source,name):
    m=re.search(r'\b(?:static )?(?:void|float|bool) '+name+r'\([^;{}]*\)\s*\{',source)
    assert m,name
    start=m.start();brace=source.index('{',start);depth=1
    for end in range(brace+1,len(source)):
        depth+=(source[end]=='{')-(source[end]=='}')
        if not depth:return source[start:end+1]
    raise AssertionError(name)

ui=(root/'nvse/GameUI.h').read_text();a=ui.index('enum VisibilityFlags',ui.index('class HUDMainMenu'));b=ui.index('};',a)+2
visibility_enum=ui[a:b]
hud_source=(root/'drivables/DrivingHUD.cpp').read_text()
mask=re.search(r'constexpr UInt32 kDrivingHUDMask =[^;]+;',hud_source).group()
a=core.index('\n\t\tbool boost = false;',core.index('static bool ProduceDrivingControls('));b=core.index('\n\t\tcontrols =',a)
block=core[a:b].replace('return false;', 'return;')
config_source=(root/'drivables/Config.h').read_text()
boost_tunables=''.join(re.search(r'\bfloat '+name+r' = [^;]+;',config_source).group().replace(' = ','=') for name in ('boostDrain','boostRecharge','boostResume'))

def signals(marker):
    start=core.index('CycleAnim::Signals sig;',core.index(marker))
    end=core.index('CycleAnim::Update(',start)
    return core[start:end]+'return sig;'

if 'CycleRiderPresentation::UpdateCycle(' in core:
    owner=(root/'drivables/CycleRiderPresentation.cpp').read_text()
    body=function(owner,'UpdateCycle')
    player_signals=body[body.index('CycleAnim::Signals sig;'):body.index('CycleAnim::Update(')]+'return sig;'
    for current, fixture_name in {'config.':'s_cfg.', 'motion.forwardSpeed':'s_dynamics.forward',
            'motion.boost':'s_boostActive', 'motion.airborne':'s_airborne',
            'motion.cadenceRPM':'s_cur->drivetrain.rpm', 'motion.pedalling':'(s_actions.throttle > .1f)',
            'held(':'Held(', 's_jumpPending':'s_cycleJumpFired'}.items():
        player_signals=player_signals.replace(current,fixture_name)
else:
    player_signals=signals('if (!s_cfg.deckPropulsion && CycleAnim::Active())')
npc_signals=signals('else if (CycleAnim::Active(s_cycleAnim))')
# the visibility enumeration is taken from the SDK, rather than reproduced in the fixture
fixture=r'''
#include "dynamics/RaceCycle.h"
#include "drivables/CycleAnim.h"
#include "drivables/RideControlsPolicy.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <functional>
using UInt32=unsigned;
constexpr unsigned kAVCode_ActionPoints=12;
unsigned s_cycleAPGeneration=0,spends=0,visibilityCalls=0;float lastCost=0;
std::function<void()> onAP;
bool playerExists=true,vehicleExists=true,godMode=false;
struct Owner {float ap=100;float GetActorValue(unsigned av){assert(av==12);return ap;}};
struct PlayerCharacter {
 Owner avOwner;bool dead=false;
 static PlayerCharacter* GetSingleton();bool GetDead(){return dead;}
 void DamageActionPoints(float cost){assert(cost>0&&std::isfinite(cost));++spends;lastCost=cost;if(!godMode)avOwner.ap-=cost;if(onAP)onAP();}
};
PlayerCharacter player;PlayerCharacter* PlayerCharacter::GetSingleton(){return playerExists?&player:nullptr;}
struct TESObjectREFR {} vehicle;
TESObjectREFR* ResolveVehicleRef(){return vehicleExists?&vehicle:nullptr;}
struct Config {bool bicycle=true,motorcycle=false,boat=false,fixedWing=false,boostOn=true,humanPowered=false;float topSpeed=560,bicycleStandRise=0;unsigned keyBoost=0,keyLeft=1,keyRight=2,keyBack=3,keyAction=4;float driveLegs=0,driveArms=0,steerArms=0,mountLegs=0;'''+boost_tunables+r'''};
Config s_cfg;
bool keys[5]={},s_cycleJumpFired=false;
bool KeyHeld(unsigned key){return keys[key];}
namespace RideControls=Drivables::RideControls;
bool Held(RideControls::Action action){
 switch(action){
 case RideControls::Action::MoveLeft:return KeyHeld(s_cfg.keyLeft);
 case RideControls::Action::MoveRight:return KeyHeld(s_cfg.keyRight);
 case RideControls::Action::MoveBack:return KeyHeld(s_cfg.keyBack);
 case RideControls::Action::Jump:return KeyHeld(s_cfg.keyAction);
 case RideControls::Action::Boost:return KeyHeld(s_cfg.keyBoost);
 default:assert(false);return false;
 }
}
struct {float forward=4;}s_dynamics;
struct {float steer=0,brake=0,reverse=0,throttle=1;bool boost=false;}s_actions;
struct VehicleSessionState {bool driving=true;bool flightAuthority=false;UInt32 vehicle=100;bool blocked=false;float charge=100;bool boostActive=false;struct {float rpm=60;}drivetrain;};
VehicleSessionState bank,replacement;VehicleSessionState* s_cur=&bank;
#define s_driving (s_cur->driving)
#define s_vehRefID (s_cur->vehicle)
#define s_boostCharge (s_cur->charge)
#define s_boostBlocked (s_cur->blocked)
#define s_boostActive (s_cur->boostActive)
bool s_aiDriving=false,s_engineOn=true,s_airborne=false,s_rollover=false;
struct {bool active=false;}s_hkRollover;
namespace Racing {
 RaceCycle::Energy energy;
 bool StepCycleSprint(unsigned,float dt,bool permitted,bool requested,bool& boost){boost=RaceCycle::StepEnergy(energy,RaceCore::Personality{},dt,permitted,requested,false);return true;}
}
struct HUDMainMenu {
'''+visibility_enum+r'''
 unsigned visibilityOverrides=0x1FFFF;static HUDMainMenu* Get();static void UpdateVisibilityState(){++visibilityCalls;}
};
HUDMainMenu hud;HUDMainMenu* HUDMainMenu::Get(){return &hud;}
bool UsesRotorcraftPresentation(const Config&){return false;}
bool UsesHoverBikeThrusters(const Config&){return false;}
bool IsVtolAircraft(const Config&){return false;}
bool KeepsNativeCompass(const Config&){return false;}
namespace RideTransitionAccess {struct Defaults {bool riderLimbs=true;};const Defaults& DefaultConfig(){static Defaults d;return d;}}
namespace DrivingCompass {bool active=false;}
namespace DrivingJVO {void Restore(){}}
bool s_drivingHUDHidden=false;unsigned s_drivingHUDRestore=0;
template<class...A>void Log(const char*,A...){}
'''+mask+'\n'+function(core,'CycleActionPoints')+'\n'+function(core,'SpendCycleActionPoints')+'\n'+function(hud_source,'Hide').replace('void Hide(const Config& config)', 'void HideDrivingHUD(const Config& config=s_cfg)')+'\n'+function(hud_source,'Restore').replace('void Restore()', 'void RestoreDrivingHUD()')
# early returns in the real driving block remain early returns from the fixture
fixture+='\nvoid Step(float dt=.1f,bool boostKey=true,float throttle=1,float serviceBrake=0,float handbrake=0){\nPlayerCharacter* pc=PlayerCharacter::GetSingleton();TESObjectREFR* veh=ResolveVehicleRef();bool pickupBoost=false;\n'+block+'\n}\n'
fixture+='\nCycleAnim::Signals PlayerSignals(){'+player_signals+'}\nCycleAnim::Signals NpcSignals(){'+npc_signals+'}\n'
fixture+=r'''
void fresh(){bank={};replacement={};s_cur=&bank;player={};spends=0;onAP={};playerExists=vehicleExists=true;godMode=false;s_cfg={};s_aiDriving=false;s_engineOn=true;s_airborne=s_rollover=s_hkRollover.active=false;s_boostActive=false;hud={};s_drivingHUDHidden=false;s_drivingHUDRestore=0;visibilityCalls=0;for(bool& key:keys)key=false;s_actions={};Racing::energy={};}
void AnimationChecks(){
 using namespace CyclePolicy;
 Available have;for(bool& group:have.group)group=true;
 for(bool npc:{false,true})for(float dt:{.02f,.1f}){
  fresh();s_aiDriving=npc;keys[s_cfg.keyBoost]=true;s_actions.boost=true;
  Machine machine;machine.state=kSRide;machine.stateTime=5;
  auto frame=[&](){
   Step(dt);auto sig=npc?NpcSignals():PlayerSignals();
   assert(sig.sprint==s_boostActive);
   Advance(machine,dt);CyclePolicy::Step(machine,sig,dt,have,true);
   if(!s_boostActive)assert(machine.state!=kSSprint);
  };
  for(unsigned i=0;i<30 && machine.state!=kSSprint;++i)frame();
  assert(machine.state==kSSprint);
  assert(s_boostActive && machine.stateTime==0);
  player.avOwner.ap=0;Racing::energy.reserve=0;
  frame();assert(!s_boostActive && machine.state==kSRide);
  //two seconds is below the npc's fresh-burst reserve; longer recovery can legitimately restart it
  for(unsigned i=0;i<unsigned(2/dt+.5f);++i)frame();
  assert(machine.state==kSRide);
  if(!npc){
   player.avOwner.ap=50;frame();assert(!s_boostActive);
   keys[s_cfg.keyBoost]=false;Step(dt,false);assert(!PlayerSignals().sprint);
   //controller boost is already merged into boostKey, with no keyboard key held
   Step(dt,true);assert(s_boostActive && PlayerSignals().sprint);
   keys[s_cfg.keyBoost]=true;Step(dt,true,1,1);assert(!s_boostActive && !PlayerSignals().sprint);
  }
 }
 fresh();s_boostActive=true;s_cur=&replacement;
 assert(!PlayerSignals().sprint && !NpcSignals().sprint);
 s_cur=&bank;assert(PlayerSignals().sprint && NpcSignals().sprint);
}
int main(){
 fresh();HideDrivingHUD();assert(hud.visibilityOverrides&HUDMainMenu::kActionPoints);assert(!(hud.visibilityOverrides&HUDMainMenu::kHitPoints));assert(!(s_drivingHUDRestore&HUDMainMenu::kActionPoints));RestoreDrivingHUD();assert(hud.visibilityOverrides==0x1FFFF && visibilityCalls==2);
 fresh();hud.visibilityOverrides&=~HUDMainMenu::kActionPoints;unsigned original=hud.visibilityOverrides;HideDrivingHUD();RestoreDrivingHUD();assert(hud.visibilityOverrides==original);
 fresh();s_cfg.bicycle=false;HideDrivingHUD();assert(!(hud.visibilityOverrides&HUDMainMenu::kActionPoints));RestoreDrivingHUD();assert(hud.visibilityOverrides==0x1FFFF);
 fresh();for(unsigned i=0;i<10;++i)Step();assert(spends==10 && std::fabs(player.avOwner.ap-82)<.001f && s_boostActive);
 Step(.1f,false);assert(spends==10 && !s_boostActive && std::fabs(player.avOwner.ap-82)<.001f);
 for(unsigned gate=0;gate<7;++gate){fresh();keys[s_cfg.keyBoost]=true;if(gate==0)s_cfg.boostOn=false;if(gate==1)s_engineOn=false;if(gate==2)s_airborne=true;if(gate==3)s_rollover=true;if(gate==4)s_hkRollover.active=true;Step(.1f,true,gate==5?0:1,gate==6?1:0);assert(!spends&&!s_boostActive&&!PlayerSignals().sprint);}
 fresh();Step(.1f,true,1,0,1);assert(!spends&&!s_boostActive);
 fresh();player.avOwner.ap=1;Step();assert(!spends&&!s_boostActive&&s_boostBlocked);player.avOwner.ap=50;Step();assert(!spends&&!s_boostActive);Step(.1f,false);Step();assert(spends==1&&s_boostActive);
 fresh();godMode=true;Step();assert(spends==1&&player.avOwner.ap==100&&s_boostActive);
 fresh();s_cfg.bicycle=false;s_cfg.humanPowered=true;Step();assert(!spends&&s_boostActive&&s_boostCharge<100);
 for(unsigned gate=0;gate<5;++gate){fresh();onAP=[gate](){if(gate==0){++s_cycleAPGeneration;}if(gate==1)s_cur=&replacement;if(gate==2)s_driving=false;if(gate==3)vehicleExists=false;if(gate==4)player.dead=true;};Step();assert(spends==1&&!s_boostActive&&!replacement.blocked);}
 fresh();assert(!SpendCycleActionPoints(0)&&!SpendCycleActionPoints(-1)&&!SpendCycleActionPoints(NAN)&&!SpendCycleActionPoints(INFINITY)&&!spends);player.avOwner.ap=NAN;assert(CycleActionPoints()==0);playerExists=false;assert(CycleActionPoints()==0);
 AnimationChecks();
 puts("PASS native AP spending, HUD overrides, AV callback invalidation, player/NPC sprint authorization, immediate exhausted animation exit at 20/100 ms, held/released/controller input and bank isolation");
}
'''
with TemporaryDirectory(prefix='cycle-ap-') as directory:
    cpp=Path(directory)/'test.cpp';exe=Path(directory)/'test';cpp.write_text(fixture)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
