"""Exercise production vehicle bindings through controller loss and hull replacement."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess
root=Path(__file__).resolve().parents[1]
capacity=int(re.search(r'kPairs\s*=\s*(\d+)',(root/'drivables/MountPairRegistry.h').read_text()).group(1))
source=(root/'drivables/MountProxyPair.cpp').read_text()
def function(signature):
 start=source.index(signature)
 end=source.index('\n\t}',start)+len('\n\t}')
 return source[start:end]
code='\n'.join(function(signature) for signature in ('\tstatic bool Refuse(', '\tbool BindVehicle(', '\tunsigned VehicleForRider(', '\tbool OwnCollision(', '\tvoid Unbind(', '\tvoid Reset('))
fixture=r'''
#include "drivables/MountPairRegistry.h"
#include <cassert>
#include <cstdio>
constexpr unsigned kCapacity=CAPACITY;
struct TESObjectREFR {
 unsigned refID=0;bool deleted=false,loaded=true;
 bool IsDeleted(){return deleted;}
 void* GetRefNiNode(){return loaded?this:nullptr;}
};
struct Phantom {void* refObject=this;};
struct bhkCharacterController {void* refObject=this;Phantom* chrPhantom=nullptr;};
struct Actor:TESObjectREFR {bhkCharacterController* controller=nullptr;};
void* GetCharCtrl(Actor* a){return a->controller;}
void Log(const char*,...){}
namespace Drivables::HorseWalkingCollision {unsigned id; unsigned ApproachHorse(){return id;} void SetApproachHorse(unsigned value){id=value;}}
namespace Drivables::MountProxyPair {
static Registry s_pairs,s_vehicles,s_hulls;
static std::atomic<bool> s_active{false};
static std::atomic<unsigned> s_contacts{0};
static bool s_ready=true;static unsigned s_refusals=0;
constexpr unsigned kRefusalLogs=16;
void Unbind(unsigned);
'''
tests=r'''
}
int main(){
 using namespace Drivables::MountProxyPair;
 Actor rider;rider.refID=20;
 Phantom phantom;bhkCharacterController controller;controller.chrPhantom=&phantom;rider.controller=&controller;
 TESObjectREFR vehicle{30},replacement{31};
 assert(BindVehicle(&rider,&vehicle,40));
 assert(VehicleForRider(20)==30 && OwnCollision(20,30) && OwnCollision(20,40));
 assert(!OwnCollision(20,50) && !OwnCollision(50,30) && !OwnCollision(20,0));
 for(unsigned i=0;i<100;++i)assert(BindVehicle(&rider,&vehicle,40));
 //a rebuilt controller needs no restoration or cached pointer update.
 bhkCharacterController rebuilt=controller;rider.controller=&rebuilt;
 assert(BindVehicle(&rider,&vehicle,40));
 assert(BindVehicle(&rider,&replacement,41));
 assert(!OwnCollision(20,30) && !OwnCollision(20,40) && OwnCollision(20,41));
 Unbind(41);assert(!VehicleForRider(20) && !s_hulls.Any() && !s_active);
 assert(BindVehicle(&rider,&vehicle,30));assert(!s_hulls.Any());
 Unbind(30);assert(!VehicleForRider(20));
 assert(BindVehicle(&rider,&vehicle,40));
 rider.controller=nullptr;assert(!BindVehicle(&rider,&vehicle,40));
 assert(!VehicleForRider(20) && !s_hulls.Any());rider.controller=&controller;
 assert(BindVehicle(&rider,&vehicle,40));vehicle.loaded=false;
 assert(!BindVehicle(&rider,&vehicle,40) && !VehicleForRider(20));vehicle.loaded=true;
 assert(BindVehicle(&rider,&vehicle,40));phantom.refObject=nullptr;
 assert(!BindVehicle(&rider,&vehicle,40) && !VehicleForRider(20));phantom.refObject=&phantom;
 for(unsigned i=0;i<kCapacity;++i){assert(s_vehicles.Bind(100+i,1000+i)&&s_hulls.Bind(100+i,2000+i));}
 assert(!s_vehicles.Bind(99,999)&&!s_hulls.Bind(99,1999));
 assert(!BindVehicle(&rider,&vehicle,40));assert(s_vehicles.HorseForRider(100)==1000);
 Drivables::HorseWalkingCollision::SetApproachHorse(500);
 Unbind(100);assert(Drivables::HorseWalkingCollision::ApproachHorse()==500);
 Unbind(500);assert(!Drivables::HorseWalkingCollision::ApproachHorse());
 Drivables::HorseWalkingCollision::SetApproachHorse(500);
 Reset();assert(!Drivables::HorseWalkingCollision::ApproachHorse());assert(!s_active && !s_vehicles.Any() && !s_hulls.Any());
 assert(BindVehicle(&rider,&vehicle,40));Unbind(20);assert(!OwnCollision(20,40));
 assert(BindVehicle(&rider,&vehicle,40));rider.deleted=true;
 assert(!BindVehicle(&rider,&vehicle,40) && !VehicleForRider(20));rider.deleted=false;
 s_ready=false;assert(!BindVehicle(&rider,&vehicle,40));
 puts("exposed bindings: idempotence, capacity, controller replacement/loss, reload, hull replacement, each teardown identity and reset passed");
}
'''
with TemporaryDirectory(prefix='exposed-binding-') as directory:
 path=Path(directory);(path/'test.cpp').write_text(fixture.replace('CAPACITY',str(capacity))+code+tests)
 subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie','-I',str(root),str(path/'test.cpp'),'-o',str(path/'test')],check=True)
 subprocess.run([str(path/'test')],check=True)
