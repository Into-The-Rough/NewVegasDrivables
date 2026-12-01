"""Exercise production NPC mount identity, ownership checks and kick recovery."""
from pathlib import Path
from TransitionFixtureSchema import legacy_transition_schema
from tempfile import TemporaryDirectory
import subprocess

root=Path(__file__).resolve().parents[1]
core=legacy_transition_schema((root/'Drivables.cpp').read_text())
events=core if 'void QueueVehicleEvent(' in core else (root/'drivables/RideEvents.cpp').read_text()
assert 'void QueueVehicleEvent(' in events
race=legacy_transition_schema((root/'drivables/Racing.cpp').read_text())
access=(root/'drivables/VehicleAccess.cpp').read_text()
api=(root/'drivables/RideApi.h').read_text()
requests=core if 'static bool StartRideRequest(' in core else (root/'drivables/RideRequests.cpp').read_text()
request_marker='static bool StartRideRequest(' if requests is core else 'bool RideRequests::Submit('
def extract(source,signature):
    a=source.index(signature);b=source.index('{',a);depth=1
    for end in range(b+1,len(source)):
        depth+=(source[end]=='{')-(source[end]=='}')
        if not depth:return source[a:end+1]
    raise AssertionError(signature)
def between(source,start,end):
    a=source.index(start);return source[a:source.index(end,a)]
fixture=r'''
#include <cassert>
#include <map>
#include <vector>
#include <cstdio>
#include "dynamics/RaceCore.h"
using UInt32=unsigned;using UInt8=unsigned char;using RaceCore::Point;
namespace ArenaVehicleAccess {bool IsLoan(unsigned){return false;}}
struct TESForm {unsigned refID=0;};
struct Actor;
struct TESObjectREFR:TESForm {
 TESForm* baseForm=nullptr;TESForm* owner=nullptr;bool actor=false,persistent=false;Point position;
 TESForm* GetOwner(){return owner;}bool IsActor(){return actor;}
 bool IsOwnedByActor(Actor*,bool);bool IsPersistent(){return persistent;}
};
struct Actor:TESObjectREFR {
 bool dead=false,knocked=false,loaded=true,isTeammate=false;void* baseProcess=this;
 bool GetDead(){return dead;}bool GetHasKnockedState(){return knocked;}
 void* GetRefNiNode(){return loaded?this:nullptr;}
};
struct PlayerCharacter:Actor {static PlayerCharacter* GetSingleton();};
PlayerCharacter pc;Actor npc,outsider;TESObjectREFR vehicle;TESForm playerBase,npcBase;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &pc;}
bool TESObjectREFR::IsOwnedByActor(Actor* who,bool){return who && owner==who->baseForm;}
TESObjectREFR* Resolve(unsigned id){return id==vehicle.refID?&vehicle:nullptr;}
TESObjectREFR* Ref(unsigned id){return id==npc.refID?&npc:Resolve(id);}
template<class...A>void Log(const char*,A...){}
template<class R,class...A>void ThisCall(unsigned,TESObjectREFR* ref,A...){ref->persistent=true;}
namespace NativeOwnership {unsigned assignments=0;void Set(TESObjectREFR* ref,TESForm* owner){ref->owner=owner;++assignments;}}
namespace HorseOwnership {bool IsKnown(unsigned){return false;}unsigned StolenFrom(unsigned){return 0;}}
namespace RideClaims {bool claimed=false;bool PlayerClaims(unsigned long){return claimed;}}
namespace VehicleGarage {bool Track(unsigned){return true;}}
namespace Racing {bool IsLoanVehicle(unsigned){return false;}}
namespace VehicleAccess {
struct Entry {bool retained=false,pendingTheft=false;unsigned stolenOwner=0;};std::map<unsigned,Entry>s_entries;
unsigned s_epoch=0,s_scanAfter=0;bool s_busy=false,s_loading=false,s_scan=false;constexpr unsigned kMaxRecords=4096;bool fault=false;
const char* Fault(unsigned){return fault?"broken":nullptr;}
'''+''.join(extract(access,s) for s in ['bool IsRetained(','UInt32 StolenFrom(','bool NpcMayUse(','bool LentToCompanion(','static bool Acquire(','void Mounted('])+r'''
}
constexpr unsigned kVev_Mount=1;
struct VehicleEvent {unsigned vehicle=0,actor=0;UInt8 kind=0;};std::vector<VehicleEvent>s_vehicleEvents;
namespace WorldDistribution {void Claim(UInt32){}}
namespace CapturedFuel {void PlayerMounts(UInt32){}}
'''+extract(events,'void QueueVehicleEvent(')+r'''
bool s_aiDriving=false;struct {unsigned refID=0;unsigned RefID()const{return refID;}}s_aiNpc;
unsigned s_chaseDriverSpawnedID=0;
struct Bank {unsigned rideDriverParamID=0;bool driveActive=false;unsigned mountPhase=0;}bank,*s_cur=&bank,s_playerSession;
void mount(){auto* veh=&vehicle;auto* pc=&::pc;
'''+between(core,'UInt32 mountedDriver =', '\n\t\ts_mountSettle')+r'''
}
namespace RiderJourneys {bool MayBoard(unsigned,unsigned,UInt8){return true;}}
namespace Racing {
using namespace RaceCore;
struct Racer {unsigned vehicle=10,driver=20;Car car;Point previous;bool knockedOff=true,mounted=false;float pending=0,offTrack=0,remountWait=2;const char* name="rider";};
bool MayUse(unsigned vehicle,unsigned driver){return vehicle==10&&driver==20;}
'''+extract(api,'enum RideSource :')+r''';
struct PendingRide {unsigned vehID=10,driverID=20,targetID=0;UInt8 source=kRide_Hotkey;bool lent=false;};
bool startAccess(TESObjectREFR* veh,Actor* driver,const char** outError){PendingRide req;req.driverID=driver?driver->refID:0;
'''+between(requests[requests.index(request_marker):],'if (!Racing::MayUse(', '\n\t\tconst char* refusal')+r'''
 return true;
}
bool ReadCar(Racer& r){r.car.p=vehicle.position;return true;}
float VehicleHealth(unsigned){return 100;}
unsigned failures=0,readyCalls=0;void Fail(Racer&,const char*){++failures;}
bool PlayerPushPending(){return false;}unsigned GetPlayerVehicle(){return 0;}
bool Ready(Racer& r,bool,float){++readyCalls;const char* reason=nullptr;
 return startAccess(Resolve(r.vehicle),(Actor*)Ref(r.driver),&reason);
}
'''+extract(race,'static void RecoverKick(')+r'''
}
void reset(){
 pc.refID=1;pc.baseForm=&playerBase;pc.actor=true;playerBase.refID=101;
 npc.refID=20;npc.baseForm=&npcBase;npc.actor=true;npcBase.refID=102;npc.knocked=false;npc.isTeammate=false;
 vehicle.refID=10;vehicle.baseForm=&npcBase;vehicle.owner=nullptr;VehicleAccess::s_entries.clear();VehicleAccess::fault=false;RideClaims::claimed=false;
 s_vehicleEvents.clear();s_aiDriving=true;s_aiNpc.refID=0;s_chaseDriverSpawnedID=0;bank.rideDriverParamID=20;
 NativeOwnership::assignments=0;Racing::failures=Racing::readyCalls=0;
}
int main(){
 reset();assert(VehicleAccess::NpcMayUse(&vehicle,&npc));mount();
 assert(s_vehicleEvents.back().actor==20&&!NativeOwnership::assignments&&!vehicle.owner);
 assert(VehicleAccess::NpcMayUse(&vehicle,&npc)&&!VehicleAccess::IsRetained(10));
 Racing::Racer racer;Racing::RecoverKick(racer,false,1);assert(racer.knockedOff&&!Racing::readyCalls);
 npc.knocked=true;Racing::RecoverKick(racer,false,1);assert(racer.knockedOff&&!Racing::readyCalls);
 npc.knocked=false;Racing::RecoverKick(racer,false,.1f);assert(!racer.knockedOff&&racer.mounted&&!Racing::failures&&Racing::readyCalls==1);
 reset();s_aiNpc.refID=30;mount();assert(s_vehicleEvents.back().actor==30&&!NativeOwnership::assignments);
 reset();s_chaseDriverSpawnedID=40;mount();assert(s_vehicleEvents.back().actor==40&&!NativeOwnership::assignments);
 reset();bank.rideDriverParamID=0;mount();assert(s_vehicleEvents.back().actor==0&&!NativeOwnership::assignments);
 reset();s_aiDriving=false;mount();assert(s_vehicleEvents.back().actor==1&&NativeOwnership::assignments==1&&vehicle.owner==&playerBase);
 assert(VehicleAccess::IsRetained(10)&&!VehicleAccess::NpcMayUse(&vehicle,&npc));
 //a script may put the player's companion at the wheel of the player's own ride, nobody else's and no stranger
 npc.isTeammate=true;assert(VehicleAccess::LentToCompanion(&vehicle,&npc)&&!VehicleAccess::NpcMayUse(&vehicle,&npc));
 npc.isTeammate=false;assert(!VehicleAccess::LentToCompanion(&vehicle,&npc));
 reset();npc.isTeammate=true;assert(!VehicleAccess::LentToCompanion(&vehicle,&npc));
 reset();VehicleAccess::fault=true;mount();assert(!VehicleAccess::NpcMayUse(&vehicle,&npc));
 reset();RideClaims::claimed=true;assert(!VehicleAccess::NpcMayUse(&vehicle,&npc)&&!VehicleAccess::NpcMayUse(&vehicle,nullptr));
 reset();RideClaims::claimed=true;const char* claimError=nullptr;assert(!Racing::startAccess(&vehicle,&npc,&claimError)&&claimError);
 reset();const char* error=nullptr;outsider.refID=90;assert(!Racing::startAccess(&vehicle,&outsider,&error)&&error);
 reset();vehicle.owner=&playerBase;error=nullptr;assert(!Racing::startAccess(&vehicle,&npc,&error)&&error);
 puts("PASS NPC mount identity, ownership retention, post-knock remount delay and assignment/access refusals");
}
'''
with TemporaryDirectory(prefix='cycle-mount-') as tmp:
    cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test';cpp.write_text(fixture)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
