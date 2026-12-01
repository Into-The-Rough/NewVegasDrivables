"""Run the loan vehicle adapter with asynchronous mount and callback fakes."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/HordeBuggy.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
fixture = r'''
#include <cassert>
#include <cstdio>
#include <cmath>
#include <functional>
#include <limits>
using UInt32=unsigned;
struct TESForm {unsigned refID=0;bool reference=false;bool GetIsReference(){return reference;}};
struct TESObjectREFR:TESForm {TESForm* baseForm=nullptr;bool deleted=false,node=true;bool IsDeleted(){return deleted;}void* GetRefNiNode(){return node?(void*)1:nullptr;}};
struct PlayerCharacter {float x=0;void* posRequest=nullptr;static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;}};
namespace Drivables {
 struct Config {} config;
 TESForm base{0x1000ADB,false};TESObjectREFR hull;
 unsigned ridden=0,spawns=0,mounts=0,dismounts=0,fuels=0,repairs=0,deletes=0;
 float health=100;
 float spawnedAt=0;
 float VehicleHealth(unsigned){return health;}
 bool exists=false,installed=true,profile=true,spawnOK=true,fuelOK=true,repairOK=true,busy=false;
 std::function<void()> onSpawn,onFuel,onRepair,onMount,onDelete;
 TESForm* LookupForm(unsigned id){if(id==base.refID && installed)return &base;return exists&&id==hull.refID?&hull:nullptr;}
 Config* ProfileForForm(unsigned id){return id==base.refID&&profile?&config:nullptr;}
 namespace Racing {unsigned ResolveForm(const char*,unsigned low){assert(low==0xADB);return installed?0x1000000|low:0;}}
 void Log(const char*,...){}
 unsigned GetPlayerVehicle(){return ridden;}
 bool VehicleBusy(unsigned id){assert(id==hull.refID);return busy;}
 void DismountPlayer(){++dismounts;}
 unsigned SpawnVehicle(unsigned id,PlayerCharacter* pc){assert(pc&&id==base.refID);spawnedAt=pc->x;++spawns;health=100;exists=spawnOK;unsigned result=spawnOK?hull.refID:0;if(onSpawn)onSpawn();return result;}
 bool RefuelVehicle(unsigned id){assert(exists&&id==hull.refID);++fuels;if(onFuel)onFuel();return fuelOK;}
 bool RepairVehicle(unsigned id){assert(exists&&id==hull.refID);++repairs;if(onRepair)onRepair();return repairOK;}
 bool MountPlayerOn(unsigned id){assert(exists&&id==hull.refID);++mounts;if(onMount)onMount();return true;}
 void SafeDeleteSpawnedRef(TESObjectREFR* ref){assert(ref==&hull);++deletes;exists=false;if(onDelete)onDelete();}
}
'''
tests = r'''
using namespace Drivables;
using namespace Drivables::HordeBuggy;
static void Fresh(){Reset();hull.refID=0xFF001234;hull.reference=true;hull.baseForm=&base;hull.deleted=false;hull.node=true;exists=false;health=100;installed=profile=spawnOK=fuelOK=repairOK=true;busy=false;ridden=spawns=mounts=dismounts=fuels=repairs=deletes=0;onSpawn=onFuel=onRepair=onMount=onDelete={};}
static void Tick(float dt=.6f){Update(dt,true,true,false);}
static void Seated(){Begin();Tick();assert(spawns==1&&fuels==1&&repairs==1&&mounts==1&&!Ready());ridden=hull.refID;Tick();assert(Ready());}
int main(){
 Fresh();assert(Available());profile=false;assert(!Available());profile=true;installed=false;assert(!Available());
 Fresh();Begin();Update(30,false,true,false);Update(30,true,true,true);Tick(-1);Tick(std::numeric_limits<float>::quiet_NaN());assert(spawns==0&&!Failed());
 hull.node=false;Tick();assert(spawns==1&&fuels==1&&repairs==1&&mounts==0);Tick();assert(spawns==1&&mounts==0);hull.node=true;busy=true;Tick();assert(mounts==0);busy=false;Tick();assert(mounts==1&&!Ready());ridden=hull.refID;Tick();assert(Ready());
 Begin();Tick();assert(!Ready()&&spawns==1&&dismounts==1);ridden=0;busy=true;Tick();assert(deletes==0&&spawns==1);busy=false;Tick();assert(deletes==1&&spawns==2&&fuels==2&&repairs==2);ridden=hull.refID;Tick();assert(Ready());Cancel();assert(!Ready());
 Fresh();ridden=123;Begin();Tick();Tick();assert(dismounts==1&&spawns==0);ridden=0;Tick();assert(spawns==1);
 Fresh();spawnOK=false;Begin();Tick();assert(Failed()&&fuels==0&&mounts==0);
 Fresh();fuelOK=false;Begin();Tick();assert(Failed()&&mounts==0);
 Fresh();repairOK=false;Begin();Tick();assert(Failed()&&mounts==0);
 Fresh();Begin();Tick();Tick(21);assert(Failed()&&mounts==1);
 Fresh();Seated();Cancel();Update(1,true,false,false);assert(deletes==0);ridden=0;busy=true;Update(1,true,false,false);assert(deletes==0);busy=false;Update(1,true,false,true);assert(deletes==0);Update(1,true,false,false);Update(1,true,false,false);assert(deletes==1);
 Fresh();Seated();Reset();ridden=0;Update(1,true,false,false);assert(deletes==0&&!Ready());
 Fresh();onSpawn=[](){Reset();Tick();};Begin();Tick();assert(spawns==1&&fuels==0&&!Ready());
 Fresh();onFuel=[](){Reset();Tick();};Begin();Tick();assert(fuels==1&&repairs==0&&!Ready());
 Fresh();onRepair=[](){Cancel();Tick();};Begin();Tick();assert(repairs==1&&mounts==0&&!Ready());
 Fresh();onMount=[](){Reset();Tick();};Begin();Tick();assert(mounts==1&&!Ready());
 Fresh();Seated();Cancel();ridden=0;onDelete=[](){Update(1,true,false,false);};Update(1,true,false,false);assert(deletes==1);
 Fresh();Seated();ridden=0;health=0;assert(Destroyed());Cancel();Begin();busy=true;Tick();assert(spawns==1&&deletes==0);busy=false;Tick();assert(spawns==2&&deletes==1&&fuels==2&&repairs==2);ridden=hull.refID;Tick();assert(Ready()&&!Destroyed());
 Fresh();Seated();hull.deleted=true;assert(Destroyed());
 Fresh();Seated();ridden=0;assert(!Ready()&&!Destroyed());ridden=123;assert(!Ready()&&!Destroyed());ridden=hull.refID;assert(Ready());
 Fresh();Seated();Cancel();ridden=0;Begin();onDelete=[](){Reset();};Tick();assert(deletes==1&&spawns==1&&!Ready());
 Fresh();PlayerCharacter::GetSingleton()->x=900;Seated();Begin();Update(1,true,true,true);assert(spawns==1&&spawnedAt==900);ridden=0;PlayerCharacter::GetSingleton()->posRequest=(void*)1;Tick(30);assert(spawns==1&&deletes==0&&!Failed());PlayerCharacter::GetSingleton()->x=100;PlayerCharacter::GetSingleton()->posRequest=nullptr;Tick();assert(spawns==2&&deletes==1&&spawnedAt==100);
 puts("horde buggy: supplied on foot, asynchronous boarding, restart, failures, personal ride, retirement and callback resets passed");
}
'''
with TemporaryDirectory(prefix='horde-buggy-') as tmp:
    path = Path(tmp) / 'buggy.cpp'
    path.write_text(fixture + source + tests)
    exe = Path(tmp) / 'buggy'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', str(path), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
