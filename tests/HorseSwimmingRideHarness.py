"""Replay the player's actual ride admission and non-horse flooding branches."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
core = (ROOT / 'Drivables.cpp').read_text()
start = core.index('static void UpdateLivingMount(')
start = core.index('{', start) + 1
end = core.index('\t\tauto mountContinuation =', start)
entry = core[start:end]
start = core.index('\t\tif (UsesHullWaterDamage(s_cfg)) {', core.index('static bool PrepareDrivingFrame('))
end = core.index('\n\tstatic bool ProduceDrivingControls(', start)
water = core[start:end].rstrip()
assert water.endswith('}')
water = water[:-1]

fixture = r'''
#include <cassert>
#include <cstdio>
#include <initializer_list>
struct TESObjectREFR {unsigned refID=1;struct {float x=0,y=0,z=0;} position;};
struct Actor:TESObjectREFR {enum {kLifeState_Restrained=5};bool swimming=false;};
struct PlayerCharacter:Actor {};
namespace hkpCharacterState {constexpr unsigned kState_OnGround=0;}
struct bhkCharacterController {struct {unsigned hkState=0;} chrContext;};
bhkCharacterController controller;
void* GetCharCtrl(Actor*){return &controller;}
bool s_livingMountJumping=false;
unsigned s_livingMountSolo=0xFF;
float s_livingMountAirSeconds=0;
extern bool tether;
TESObjectREFR post;
TESObjectREFR* GetCrosshairRef(){return tether?&post:nullptr;}
namespace HorseGateTransit {bool TryActivate(PlayerCharacter*,Actor*,TESObjectREFR*,bool){return false;}}
struct Config {bool hull=false,motor=false,pedal=false;} s_cfg;
struct Session {int mountSeat=0,transition=0;} bank,*s_cur=&bank;
bool s_prevExitKey=false,s_aiDriving=false,key=false,tether=false;
namespace Racing {bool Hold(unsigned){return false;}}
unsigned s_mountPhase=0,stops=0,messages=0,exits=0,reached=0;
bool retained=false;
void SetVehicleLifeState(Actor*,unsigned){}
void TraceCameraHandoff(const char*){}
namespace MountSeat {void SyncHome(int&,Actor*){}}
namespace RideControls {enum class Action {Exit};bool Held(Action){return key;}}
namespace HorseTethers {bool IsPost(TESObjectREFR* ref){return ref==&post;}}
bool TryBeginHorseTether(Actor*,TESObjectREFR*){return tether;}
namespace RideTransition {void BeginExit(int&){++exits;}}
bool ActorInWater(Actor* actor){return actor&&actor->swimming;}
void CornerMessage(const char*){++messages;}
void StopDriving(bool,bool=false,bool=false,bool retain=false){++stops;retained=retain;}
void Log(const char*,...){}
void PlayVehicleSound(const char*,float){}
void PlayAttachedVehicleSound(const char*,float){}
bool UsesHullWaterDamage(Config config){return config.hull;}
bool IsMotorized(Config config){return config.motor;}
bool IsPedalBike(Config config){return config.pedal;}
namespace VehicleWater {struct Result {bool floodStarted=false,destroy=false;};}
namespace VehicleWaterRuntime {VehicleWater::Result outcome;VehicleWater::Result ObserveDriven(TESObjectREFR*,Config,float){return outcome;}}
void Reset(){stops=messages=exits=reached=0;s_prevExitKey=s_aiDriving=key=tether=retained=false;s_mountPhase=0;s_cfg={};VehicleWaterRuntime::outcome={};}
'''
production = 'void Ride(Actor* mount,PlayerCharacter* pc){\n' + entry + '\n++reached;\n}\n'
production += 'bool Vehicle(Actor* actor,PlayerCharacter* pc,TESObjectREFR* veh,float dt){\n' + water + '\n}\n'
checks = r'''
int main(){
 Actor horse;PlayerCharacter player;
 for(bool horseWet:{false,true})for(bool riderWet:{false,true}){
  Reset();horse.swimming=horseWet;player.swimming=riderWet;
  Ride(&horse,&player);assert(reached==1&&!stops&&!messages&&!exits);
  key=true;Ride(&horse,&player);assert(reached==1&&!stops&&exits==1);
  Ride(&horse,&player);assert(reached==2&&exits==1);
 }
 Reset();horse.swimming=player.swimming=true;key=true;s_mountPhase=1;
 Ride(&horse,&player);assert(reached==1&&!stops&&!exits);
 Reset();key=tether=true;Ride(&horse,&player);assert(!reached&&!stops&&!exits);
 for(bool ai:{false,true}){
  Reset();s_aiDriving=ai;s_cfg.hull=s_cfg.motor=true;VehicleWaterRuntime::outcome.floodStarted=true;
  assert(!Vehicle(&horse,&player,&horse,.016f)&&stops==1&&retained&&messages==unsigned(!ai));
  Reset();s_aiDriving=ai;s_cfg.hull=true;VehicleWaterRuntime::outcome.destroy=true;
  assert(!Vehicle(&horse,&player,&horse,.016f)&&stops==1&&retained);
  Reset();s_aiDriving=ai;s_cfg.pedal=true;horse.swimming=true;
  assert(!Vehicle(&horse,&player,&horse,.016f)&&stops==1&&!retained);
  Reset();s_aiDriving=ai;horse.swimming=false;player.swimming=true;
  assert(Vehicle(&horse,&player,&horse,.016f)==ai&&stops==unsigned(!ai));
 }
 Reset();horse.swimming=player.swimming=false;assert(Vehicle(&horse,&player,&horse,.016f)&&!stops);
 puts("horse swimming admission, manual exit/latch/tether and vehicle flooding branches passed");
}
'''
with TemporaryDirectory(prefix='horse-swim-ride-') as temp:
    temp = Path(temp)
    source = temp / 'test.cpp'
    source.write_text(fixture + production + checks)
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']]:
        binary = temp / 'test'
        subprocess.run(['g++', '-std=c++17', *flags, str(source), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
