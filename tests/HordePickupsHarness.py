"""Run pickup orchestration with repair/wipeout callbacks that reset or restart the run."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root=Path(__file__).resolve().parents[1]
source=(root/'drivables/HordePickups.cpp').read_text()
source=source[:source.index('\n\tvoid Draw(')]+'\n}\n'
source='\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
fixture=r'''
#include <cassert>
#include <cstdio>
#include <random>
#include <functional>
#include <string>
#include "drivables/HordePickupPolicy.h"
#include "drivables/HordePickups.h"
#include "drivables/HordeElementPolicy.h"
#include "dynamics/DynamicsCore.h"
using UInt32=unsigned;
struct NiVector3 {float x=0,y=0,z=0;};
struct TESForm {bool GetIsReference(){return true;}};
struct TESObjectREFR:TESForm {NiVector3 position,rotation;bool IsDeleted(){return false;}} ref;
using SRWLOCK=int;
#define SRWLOCK_INIT 0
void AcquireSRWLockExclusive(SRWLOCK* lock){assert(!*lock);*lock=1;}
void ReleaseSRWLockExclusive(SRWLOCK* lock){assert(*lock);*lock=0;}
namespace Drivables {
 unsigned ridden=123,repairs=0,wipes=0,probes=0,messages=0,cryo=0,pyro=0,sounds=0;
 bool ground=true,repairResult=true;
 std::function<void()> repairCallback,wipeCallback,soundCallback;
 unsigned GetPlayerVehicle(){return ridden;}
 TESForm* LookupForm(unsigned id){return id==ridden?&ref:nullptr;}
 bool RepairVehicle(unsigned id){assert(id==ridden);++repairs;if(repairCallback){auto cb=repairCallback;cb();}return repairResult;}
 void PlayOneShotVol(const char* path,float gain){assert(std::string(path)=="Data\\Sound\\fx\\ui\\hacking\\ui_hacking_passgood.wav"&&gain==.6f);++sounds;if(soundCallback){auto cb=soundCallback;cb();}}
 void Log(const char*,...){}
 void CornerMessage(const char*){++messages;}
 namespace Horde {void Element(HordeElementPolicy::Kind kind){if(kind==HordeElementPolicy::Cryo)++cryo;else ++pyro;if(wipeCallback){auto cb=wipeCallback;cb();}} void Wipeout(){++wipes;if(wipeCallback){auto cb=wipeCallback;cb();}}}
 namespace HordeBoundary {bool allow=true;bool AllowsSpawn(float,float,bool pickup){assert(pickup);return allow;}}
 namespace Traffic {bool GroundSnap(NiVector3& p,float){++probes;p.z=0;return ground;}}
}
'''
tests=r'''
using namespace Drivables;
using namespace Drivables::HordePickups;
using namespace Drivables::HordePickupPolicy;
int main(){
 Begin(123);HordeBoundary::allow=false;Update(8,true);assert(probes==0&&!s_state.slots[Repair].live);HordeBoundary::allow=true;
 Begin(123);Update(8,false);assert(s_state.clock==0);
 Update(8,true);assert(s_state.slots[Repair].live&&probes<=6);
 auto p=s_state.slots[Repair].at;ref.position={p.x,p.y,p.z-60};
 Update(.1f,true);assert(repairs==1&&messages==1&&sounds==1&&!s_state.slots[Repair].live);
 Update(.1f,true);assert(repairs==1&&sounds==1);
 Place(s_state,Boost,{p.x,p.y,p.z});Update(.1f,true);assert(BoostFor(123)&&!BoostFor(124));
 DrivingDynamics::Parameters tuning;TuneBoost(123,tuning,true);assert(tuning.boostTorque==3);
 DrivingDynamics::Parameters other;TuneBoost(124,other,true);assert(other.boostTorque==DrivingDynamics::Parameters{}.boostTorque);
 Update(8,false);assert(BoostFor(123));Update(8,true);assert(!BoostFor(123));
 Place(s_state,Repair,{p.x,p.y,p.z});Place(s_state,Wipeout,{p.x,p.y,p.z});
 repairCallback=[](){assert(!s_lock);Reset();};unsigned before=messages;
 Update(.1f,true);assert(!s_vehicle&&wipes==0&&messages==before);repairCallback={};
 Begin(123);Place(s_state,Repair,{p.x,p.y,p.z});Place(s_state,Wipeout,{p.x,p.y,p.z});
 repairResult=false;repairCallback=[](){Begin(123);};
 Update(.1f,true);assert(wipes==0&&s_state.clock==0);repairCallback={};repairResult=true;
 Place(s_state,Wipeout,{p.x,p.y,p.z});wipeCallback=[](){Update(1,true);Reset();};
 Update(.1f,true);assert(wipes==1&&!s_vehicle);wipeCallback={};
 Begin(123);Place(s_state,Cryo,{p.x,p.y,p.z});Place(s_state,Pyro,{p.x,p.y,p.z});
 Update(.1f,true);assert(cryo==1&&pyro==1);Update(.1f,true);assert(cryo==1&&pyro==1);
 Place(s_state,Cryo,{p.x,p.y,p.z});Place(s_state,Pyro,{p.x,p.y,p.z});wipeCallback=[](){Update(1,true);Reset();};
 Update(.1f,true);assert(cryo==2&&pyro==1&&!s_vehicle);wipeCallback={};
 Begin(123);Place(s_state,Repair,{p.x,p.y,p.z});repairResult=false;unsigned heard=sounds;Update(.1f,true);assert(sounds==heard);repairResult=true;
 Place(s_state,Cryo,{p.x,p.y,p.z});Place(s_state,Pyro,{p.x,p.y,p.z});unsigned pyroBefore=pyro;heard=sounds;before=messages;
 soundCallback=[](){Update(1,true);Reset();};Update(.1f,true);assert(sounds==heard+1&&messages==before&&pyro==pyroBefore);soundCallback={};
 Begin(123);ground=false;probes=0;Update(8,true);assert(probes==6&&!s_state.slots[Repair].live);
 Update(.1f,true);assert(probes==6);
 ridden=456;Update(5,true);assert(s_state.clock==8.1f);Reset();assert(!BoostFor(123));
 puts("horde pickups: placement budget, pause, collection, repair, boost, wrong ride, reset/restart during effects and reentry passed");
}
'''
with TemporaryDirectory(prefix='horde-pickups-') as tmp:
    path=Path(tmp)/'pickups.cpp';path.write_text(fixture+source+tests);exe=Path(tmp)/'pickups'
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie','-I',str(root),str(path),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
