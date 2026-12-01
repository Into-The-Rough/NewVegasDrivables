"""Run the production loan reset at engine boundaries, including interrupted calls."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = '\n'.join(line for line in (ROOT / 'drivables/ArenaLoans.cpp').read_text().splitlines() if not line.startswith('#include'))
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <type_traits>
#include <vector>
using UInt32 = unsigned;
constexpr unsigned kFormType_TESObjectREFR=1;
struct NiVector3 {float x=0,y=0,z=0;};
struct TESForm {unsigned refID=0,typeID=1;bool deleted=false;bool IsDeleted(){return deleted;}};
struct TESWorldSpace:TESForm{};
struct TESObjectCELL {bool attached=true;bool IsAttached(){return attached;}} cell;
struct TESObjectREFR:TESForm {
 TESForm* baseForm=nullptr;NiVector3 position,rotation;TESObjectCELL* parentCell=&cell;
 bool disabled=false,node=true;unsigned cargo=42;float health=12,fuel=5;
 bool GetDisabled(){return disabled;}
};
struct PlayerCharacter:TESObjectREFR {static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
std::map<unsigned,TESForm*> forms;
unsigned clockTick=1000,epoch=1,occupied=0,passenger=0,hitched=0,coasting=0;bool arena=true,travelling=false;
std::vector<std::string> calls;
std::function<void(const char*)> callback;
TESWorldSpace world;
unsigned GetTickCount(){return clockTick;}
void event(const char* name){calls.emplace_back(name);if(callback)callback(name);}
namespace Drivables {
 TESForm* LookupForm(unsigned id){return forms.count(id)?forms[id]:nullptr;}
 unsigned BuiltinVehicleLow(unsigned id){return (id>>24)==0x2C?id&0xFFFFFF:0;}
 unsigned SpawnedActorWorld(){return epoch;}
 bool VehicleBusy(unsigned id){return id==occupied;}
 bool RideVehicleRidden(unsigned){return false;}
 bool IsUnoccupiedCoasting(unsigned id){return id==coasting;}
 namespace SeatOccupancy {unsigned Count(unsigned id){return id==passenger;}}
 void Log(const char*,...){}
 constexpr unsigned kAddr_RefrDisable=0x574400;
 namespace ArenaLoans {constexpr unsigned kLoanCount=3;}
 namespace ArenaVehicleAccess {bool MayTravel(unsigned ref,unsigned base,unsigned dest){
  unsigned low=ref&0xFFFFFF;bool loan=low==0x030F00||low==0x030DA0||low==0x030EDD;
  return dest==0x2C030801||(!loan&&base!=0x2C000CDA&&base!=0x2C000CCC);}}
 namespace Thunderdome {bool InArena(){return arena;}}
 namespace RaceTravel {bool Busy(){return travelling;}}
 namespace Racing {unsigned ResolveForm(const char*,unsigned low){return 0x2C000000|low;}}
 namespace Trailer {bool IsHitched(unsigned id){return id==hitched;}}
 namespace VehicleAccess {void Forget(unsigned){event("forget ownership");}}
 namespace VehicleFlames {void Forget(unsigned){event("extinguish");}}
 namespace OneBody {
  void ForgetHull(unsigned){event("forget hull");}
  bool EnsureHull(TESObjectREFR* ref){assert(!ref->disabled);event("adopt");return true;}
  bool SettleWhenConfigured(unsigned){event("settle");return true;}
 }
 template<class R> R ThisCall(unsigned addr,TESObjectREFR* ref){
  if constexpr(std::is_pointer_v<R>){assert(addr==0x575D70);return &world;}
  else if(addr==kAddr_RefrDisable){ref->disabled=true;ref->node=false;event("disable");}
  else {assert(addr==0x573F40&&ref->disabled);ref->disabled=false;event("enable");}
 }
 void MoveToRefRaw(TESObjectREFR* ref,TESObjectREFR* marker,float x,float y,float z){
  assert(ref->disabled&&!ref->node&&x==0&&y==0&&z==0);ref->position=marker->position;event("move");
 }
 void SetAngleZ(TESObjectREFR* ref,float x,float y,float z){assert(ref->disabled);ref->rotation={x,y,z};event("angle");}
 bool RepairVehicle(unsigned id){static_cast<TESObjectREFR*>(forms.at(id))->health=100;event("repair");return true;}
 bool RefuelVehicle(unsigned id){static_cast<TESObjectREFR*>(forms.at(id))->fuel=100;event("fuel");return true;}
}
'''
tests = r'''
int main(){
 using namespace Drivables;
 TESForm truckBase,planeBase,markerBase;truckBase.refID=0x2C000CDA;planeBase.refID=0x2C000CCC;markerBase.refID=0x34;
 TESObjectREFR truck,plane,truckMarker,planeMarker;
 truck.refID=0x2C030F00;plane.refID=0x2C030DA0;truckMarker.refID=0x2C030F01;planeMarker.refID=0x2C030F02;
 truck.baseForm=&truckBase;plane.baseForm=&planeBase;truckMarker.baseForm=planeMarker.baseForm=&markerBase;
 truckMarker.position={31918,17400,4};planeMarker.position={34368,17700,-30.5f};planeMarker.rotation={-.1f,0,4.7f};
 for(auto* r:{&truck,&plane,&truckMarker,&planeMarker})forms[r->refID]=r;
 auto reset=[&]{++epoch;clockTick+=1000;calls.clear();callback={};occupied=passenger=hitched=coasting=0;arena=true;travelling=false;cell.attached=true;
  truck.deleted=false;truck.disabled=false;truck.node=true;truck.baseForm=&truckBase;truck.health=12;truck.fuel=5;forms[truck.refID]=&truck;};
 reset();assert(ArenaLoans::Prepare(0));
 assert(truck.cargo==42&&truck.health==100&&truck.fuel==100&&!truck.disabled&&truck.position.x==31918);
 assert(ArenaLoans::Prepare(1)&&plane.cargo==42&&plane.rotation.x==planeMarker.rotation.x);
 assert(!ArenaLoans::Prepare(2)&&!ArenaLoans::Prepare(3));
 TESForm boardBase;boardBase.refID=0x2C000AEF;
 TESObjectREFR board,boardMarker;board.refID=0x2C030EDD;boardMarker.refID=0x2C030F04;board.baseForm=&boardBase;boardMarker.baseForm=&markerBase;
 boardMarker.position={29066.5f,16500,4};boardMarker.rotation={0,0,3.1415927f};board.position={28000,17000,4};board.health=3;
 forms[board.refID]=&board;forms[boardMarker.refID]=&boardMarker;
 reset();assert(ArenaLoans::Prepare(2)&&board.position.x==boardMarker.position.x&&board.rotation.z==boardMarker.rotation.z&&board.health==100&&!board.disabled);
 reset();board.baseForm=&truckBase;assert(!ArenaLoans::Prepare(2)&&calls.empty());board.baseForm=&boardBase;
 reset();truck.disabled=true;truck.node=false;assert(ArenaLoans::Prepare(0)&&!truck.disabled&&truck.health==100);
 for(unsigned* blocked:{&occupied,&passenger,&hitched,&coasting}){reset();*blocked=truck.refID;assert(!ArenaLoans::Prepare(0)&&calls.empty());}
 reset();cell.attached=false;assert(!ArenaLoans::Prepare(0)&&calls.empty());
 reset();travelling=true;assert(!ArenaLoans::Prepare(0)&&calls.empty());
 reset();arena=false;assert(!ArenaLoans::Prepare(0)&&calls.empty());
 reset();truck.baseForm=&planeBase;assert(!ArenaLoans::Prepare(0)&&calls.empty());
 reset();forms.erase(truck.refID);assert(!ArenaLoans::Prepare(0)&&calls.empty());
 reset();callback=[&](const char* name){if(std::string(name)=="disable")assert(!ArenaLoans::Prepare(0));};assert(ArenaLoans::Prepare(0));
 for(auto stage:{"forget hull","disable","move","angle","enable","adopt","repair","fuel","settle"}){
  reset();callback=[&](const char* name){if(std::string(name)==stage)++epoch;};
  assert(!ArenaLoans::Prepare(0));assert(calls.back()==stage);
 }
 for(unsigned mode=0;mode<4;++mode){
  reset();callback=[&](const char* name){if(std::string(name)!="disable")return;
   if(mode==0)truck.deleted=true;else if(mode==1)truck.baseForm=&planeBase;else if(mode==2)forms[truck.refID]=&plane;else occupied=truck.refID;};
  assert(!ArenaLoans::Prepare(0)&&calls.back()=="disable");
 }
 reset();world.refID=0x2C030801;assert(ArenaLoans::MayFollow(truck.refID,&player));
 world.refID=0xDA726;assert(!ArenaLoans::MayFollow(truck.refID,&player)&&!ArenaLoans::MayFollow(plane.refID,&player));
 assert(!ArenaLoans::MayFollow(board.refID,&player));
 world.refID=0x2C030801;assert(ArenaLoans::MayFollow(board.refID,&player));
 world.refID=0xDA726;truckBase.refID=0x2C000ADB;assert(!ArenaLoans::MayFollow(truck.refID,&player));
 TESObjectREFR own;own.refID=0x2C001234;own.baseForm=&boardBase;forms[own.refID]=&own;assert(ArenaLoans::MayFollow(own.refID,&player));
 puts("PASS persistent loan reset: wrecks, contents, occupants, native ordering, callbacks, replacement and travel");
}
'''
with tempfile.TemporaryDirectory(prefix='arena-loans-') as tmp:
    cpp = Path(tmp) / 'test.cpp'
    cpp.write_text(fixture + source + tests)
    for name, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = Path(tmp) / name
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', *flags, str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
