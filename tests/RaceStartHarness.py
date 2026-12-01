"""Exercise production race staging and player readiness against native boundary adapters."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
from TransitionFixtureSchema import legacy_transition_schema

root=Path(__file__).resolve().parents[1]
core=legacy_transition_schema((root/'Drivables.cpp').read_text())
race=legacy_transition_schema((root/'drivables/Racing.cpp').read_text())
entry=(root/'drivables/RideEntry.cpp').read_text()
def extract(source,start):
 a=source.index(start);b=source.index('{',a);depth=1
 for end in range(b+1,len(source)):
  depth+=(source[end]=='{')-(source[end]=='}')
  if not depth:return source[a:end+1]
 raise AssertionError(start)
stand=extract(entry,'bool StandingPoint(')
begin=extract(entry,'void Begin(State& state, TESObjectREFR* veh, bool atDoor, bool prepared)')
stage=extract(begin,'if (atDoor)')
mount=extract(core,'static bool MountPlayer(')
normal=extract(core,'bool MountPlayerOn(')
grid=extract(core,'bool MountRacePlayer(')
a=race.index('static bool Ready(');b=race.index('\n\t\tif (!r.driver)',a)
ready=race[a:b]+'\nreturn false;}\n'
for guard in ['Racing::MayUse','VehicleAccess::MountRefusal','IsVehicleLocked','InteractionKeyPresent','MountWaterBlocked']:
 assert begin.index(guard)<begin.index('if (atDoor)'),guard
fixture=r'''
#include "dynamics/RaceCore.h"
#include "dynamics/CarTransitionProfile.h"
#include <cassert>
#include <cmath>
#include <cstdio>
using UInt32=unsigned long;
using namespace RaceCore;
struct NiVector3{float x=0,y=0,z=0;};
struct TESObjectREFR {UInt32 refID=0;NiVector3 position,rotation;bool IsActor(){return false;}void* GetRefNiNode(){return this;}};
struct Config {bool oneBody=true,havokDrive=true,livingMount=false;float exitSideOffset=130;};
Config profile;
struct Actor:TESObjectREFR{};
struct PlayerCharacter:Actor{static PlayerCharacter* GetSingleton();};
PlayerCharacter pc;PlayerCharacter* PlayerCharacter::GetSingleton(){return &pc;}
TESObjectREFR car;
struct Session {bool driving=false,driveActive=false;unsigned mountPhase=0;UInt32 mountVeh=0;struct Transition {} transition;} s_playerSession;
Session* s_cur=&s_playerSession;
unsigned& s_mountPhase=s_playerSession.mountPhase;UInt32& s_mountVehID=s_playerSession.mountVeh;
namespace RideTransition {bool Requested(const Session::Transition&,UInt32 id){return s_mountPhase!=0 && s_mountVehID==id;}}
bool active=true,permission=true,available=true,refused=false,clip=true,road=true,bodyReady=true;
unsigned teleports=0,walkClears=0,starts=0,relocations=0;
unsigned healthRestores=0;
float restoredDamage=0;
float savedFuel=-1;
namespace Racing {bool Hold(UInt32 id){return active && id==car.refID;}bool MayUse(UInt32 id,UInt32 actor){return permission && id==car.refID && actor==pc.refID;}}
namespace OneBody {
 bool IsHull(UInt32 id){return id==car.refID;}
 bool ReadyForDrive(UInt32){return bodyReady;}
 bool Relocate(TESObjectREFR*,NiVector3,float){++relocations;return true;}
 float Health(UInt32){return 100;}
 void Damage(UInt32 id,float amount,bool allowFire){assert(id==car.refID&&!allowFire);++healthRestores;restoredDamage=amount;}
}
struct BankScope{BankScope(Session*){}};
bool AnySessionDriving(UInt32){return false;}
TESObjectREFR* ApiResolveVehicle(UInt32 id){return available && id==car.refID?&car:nullptr;}
TESObjectREFR* Ref(UInt32 id){return ApiResolveVehicle(id);}
bool IsLivingMountActor(TESObjectREFR*){return false;}
bool LivingMountAvailable(Actor*){return false;}
bool AiVehicleAlive(TESObjectREFR* ref){return ref!=nullptr;}
bool CarProfile(TESObjectREFR*,CarTransitionProfile::Profile& p){if(!clip)return false;p=CarTransitionProfile::kProfiles[CarTransitionProfile::kOldRustyCar];return true;}
namespace HorseMount {bool MountGroundPoint(TESObjectREFR*,const Config&,bool,NiVector3&,float&){return false;}}
namespace CycleBoarding {bool StandingPoint(TESObjectREFR*,NiVector3&,float&){return false;}}
namespace RaceGrid {bool PlacePlayer(unsigned,const NiVector3&,float){assert(false);return false;}}
unsigned s_kickGeneration=0;
bool ResolveDriverBodySeat(TESObjectREFR*,NiVector3& seat){seat={};return true;}
void ClearWalkerVelocity(Actor* actor){assert(actor==&pc);++walkClears;}
void TeleportActor(Actor* actor,const NiVector3& at){assert(actor==&pc && !s_playerSession.driving && !s_mountPhase && road);actor->position=at;++teleports;}
void SetAngleZ(TESObjectREFR* ref,float x,float y,float z){ref->rotation={x,y,z};}
template<class...A>void Log(const char*,A...){}
bool SetVehicleFuel(UInt32,float fuel){savedFuel=fuel;return true;}
UInt32 GetPlayerVehicle(){return s_playerSession.driving?car.refID:0;}
struct Racer {UInt32 vehicle=0;float pending=0,hp=-1,fuel=-1;bool positioned=false,mounted=false,boarded=false,returning=false;Car car;Point staging;};
bool RoadReady(const Car&,bool){return road;}
'''
bridge='void BeginMount(TESObjectREFR* veh,bool atDoor){if(refused)return; PlayerCharacter* pc=PlayerCharacter::GetSingleton();Config* mountConfig=&profile;'+stage+'s_mountPhase=1;s_mountVehID=veh->refID;++starts;}\n'
tests=r'''
void reset(){s_playerSession={};teleports=walkClears=starts=relocations=healthRestores=0;restoredDamage=0;pc.refID=20;pc.position={63500,25000,-332};car.refID=100;car.position={60136,24216,-336};car.rotation={};active=permission=available=clip=road=bodyReady=true;refused=false;}
int main(){
 reset();NiVector3 feet;float yaw=0;assert(StandingPoint(&car,feet,yaw));
 assert(MountRacePlayer(car.refID));
 assert(teleports==1 && walkClears==1 && starts==1 && s_mountPhase==1);
 assert(std::hypot(pc.position.x-feet.x,pc.position.y-feet.y)<.001f);
 assert(pc.rotation.z==yaw && car.position.x==60136 && car.position.y==24216);
 assert(!MountRacePlayer(car.refID) && teleports==1);
 reset();assert(MountPlayerOn(car.refID) && !teleports && starts==1);
 reset();active=false;assert(!MountRacePlayer(car.refID) && !teleports);
 reset();permission=false;assert(!MountRacePlayer(car.refID) && !teleports);
 reset();s_playerSession.driving=true;assert(!MountRacePlayer(car.refID) && !teleports);
 reset();refused=true;assert(!MountRacePlayer(car.refID) && !teleports && !starts);
 reset();clip=false;assert(MountRacePlayer(car.refID) && teleports==1 && starts==1);
 assert(std::fabs(pc.position.y-(car.position.y+130))<.001f);
 reset();clip=false;profile.havokDrive=false;assert(!MountRacePlayer(car.refID) && !teleports);profile.havokDrive=true;
 reset();available=false;assert(!MountRacePlayer(car.refID) && !teleports);
 reset();car.position.x=NAN;assert(!MountRacePlayer(car.refID) && !teleports);
 reset();Racer r;r.vehicle=car.refID;r.car.p={60136,24216,-324};
 road=false;assert(!Ready(r,true,.1f) && !teleports && !r.mounted && !r.boarded);
 road=true;bodyReady=false;assert(!Ready(r,true,.1f) && !teleports);
 bodyReady=true;assert(!Ready(r,true,.1f) && teleports==1 && r.mounted && !r.boarded);
 assert(!Ready(r,true,.1f) && teleports==1);
 s_playerSession.driving=true;s_playerSession.driveActive=true;assert(!Ready(r,true,.1f) && !r.boarded);
 s_playerSession.mountPhase=0;assert(Ready(r,true,.1f) && r.boarded && teleports==1);
 reset();r=Racer{};r.vehicle=car.refID;r.hp=75;
 assert(!Ready(r,true,.1f)&&healthRestores==1&&restoredDamage==25);
 assert(!Ready(r,true,.1f)&&healthRestores==1);
 reset();r=Racer{};r.vehicle=car.refID;r.positioned=true;r.mounted=true;
 s_playerSession.driving=s_playerSession.driveActive=true;
 assert(Ready(r,true,.1f) && r.boarded && !teleports && !starts && !relocations);
 puts("PASS race-only door staging before entry, ordinary entry unchanged, no live-car move, permission/state/invalid/refusal checks, loaded-road gate, one request while boarding, seated latch only on completed mount and existing driver untouched");
}
'''
with TemporaryDirectory(prefix='race-start-') as tmp:
 cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test'
 cpp.write_text(fixture+stand+bridge+mount+normal+grid+ready+tests)
 subprocess.run(['g++','-std=c++17','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
