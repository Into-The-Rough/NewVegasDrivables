"""Exercise production race ownership and loaded-area hook routing with native I/O adapters."""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source_root = Path(sys.argv[1]) if len(sys.argv) > 1 else root
racing = (source_root / 'drivables/Racing.cpp').read_text()
drivables = (source_root / 'Drivables.cpp').read_text()
corridor = (source_root / 'drivables/RaceCorridor.cpp').read_text()
core = (root / 'drivables/CoreState.h').read_text()


def between(source, start, end):
    at = source.index(start)
    return source[at:source.index(end, at)]


code = r'''
#include "drivables/Racing.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <xmmintrin.h>
#define __fastcall
using UInt8=std::uint8_t;
using UInt32=unsigned long;
using namespace RaceCore;
struct TESWorldSpace;
struct TESObjectCELL {
 TESWorldSpace* worldSpace=nullptr;
 unsigned stage=6;
 bool IsAttached() const { return stage==6; }
};
constexpr unsigned kFormType_TESWorldSpace=65;
struct TESForm { unsigned typeID=kFormType_TESWorldSpace; };
struct TESWorldSpace : TESForm {
 TESObjectCELL* cell=nullptr;
 TESObjectCELL* GetCellAtPos(__m128) { return cell; }
};
struct TESObjectREFR {
 UInt32 refID=0;
 Point position;
 TESObjectCELL* parentCell=nullptr;
 bool node=true;
 void* GetRefNiNode() { return node ? this : nullptr; }
};
struct Actor : TESObjectREFR {};
struct PlayerCharacter : Actor { static PlayerCharacter* GetSingleton(); };
struct bhkRigidBody { float velocity=25, height=-336; };
struct LoadedAreaBound {};
struct VehicleSessionState {
 bool driving=true, driveActive=true;
 bool flightAuthority=false, hkLive=true, hkFollowLive=false;
 struct { bool fixedWing=false; } cfg;
 UInt32 vehRefID=0;
 UInt8* hkWorldObj=nullptr;
 struct { UInt32 refID=0;UInt32 RefID()const{return refID;} } aiNpc;
};
static PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
static TESWorldSpace world, otherWorld;
static TESObjectCELL road, elsewhere;
static TESObjectREFR cars[kRacers];
static Actor drivers[kRacers-1], unrelatedActor;
static bhkRigidBody bodies[kRacers], unrelatedBody;
static bool worldPresent=true, refsPresent=true;
static unsigned logCount=0;
static UInt32 s_mainThreadId=1, thread=1, frame=0;
static UInt32 GetCurrentThreadId() { return thread; }
static UInt32 DrivablesFrame() { return frame; }
static VehicleSessionState s_playerSession, s_aiSessions[8];
static const VehicleSessionState* PlayerFlight() { return s_playerSession.driving && s_playerSession.driveActive ? &s_playerSession : nullptr; }
constexpr UInt32 kMaxAiSessions=8;
static bool IsAiBank(const VehicleSessionState* bank) {
 for (const auto& ai:s_aiSessions) if (bank==&ai) return true;
 return false;
}
SESSIONS
static TESForm* LookupForm(UInt32 id) { return worldPresent && id==1 ? &world : nullptr; }
static void Log(const char*,...) { ++logCount; }
namespace Drivables::RaceRoad {
 static bool enabled=true, mainThread=true;
 static bool loadedActor=false, loadedBody=false;
 static unsigned counts[3];
 bool Active() { return enabled && mainThread; }
 bool KeepLoadedActor(Actor*) { return Active() && loadedActor; }
 bool KeepLoadedBody(bhkRigidBody*) { return Active() && loadedBody; }
 void BoundaryHeld(unsigned kind) { assert(kind<3); ++counts[kind]; }
}
namespace Drivables::Racing {
 struct Racer {
  struct{bool mount=false;}car;
  UInt32 vehicle=0, driver=0;
  bool mounted=true, remote=false;
  Progress progress;
  unsigned boundaryLogged=0;
 };
 static Racer s_racers[kRacers];
 static unsigned s_entrants=kRacers;
 static bool running=true;
 static float s_time=107;
 static UInt32 s_world=1;
 static Track s_track;
 bool Active() { return running; }
 static TESObjectREFR* Ref(UInt32 id) {
  if(refsPresent) for(auto& car:cars) if(car.refID==id) return &car;
  return nullptr;
 }
 static Point Position(TESObjectREFR* ref) { return ref->position; }
OWNERSHIP
}
namespace Drivables {
 static unsigned actorCalls[2], bodyCalls[2], velocityCalls;
 static Actor* lastActor;
 static bhkRigidBody* lastBody;
 static void* lastMoved;
 static const void* lastVelocity;
 namespace LoadedAreaFlightFix {
  template<unsigned N> static void NativeActor(LoadedAreaBound*,Actor* actor) {
   ++actorCalls[N];lastActor=actor;actor->position.z=-999;
  }
  template<unsigned N> static void NativeBody(LoadedAreaBound*,bhkRigidBody* body,void* moved) {
   ++bodyCalls[N];lastBody=body;lastMoved=moved;body->height=-999;body->velocity=0;
  }
  static void (*s_originalWarpActor[2])(LoadedAreaBound*,Actor*)={NativeActor<0>,NativeActor<1>};
  static void (*s_originalWarpBody[2])(LoadedAreaBound*,bhkRigidBody*,void*)={NativeBody<0>,NativeBody<1>};
FLIGHT_GATES
WARP_HOOKS
 }
 namespace RaceRoad {
  static void NativeVelocity(bhkRigidBody* body,const void* velocity) {
   ++velocityCalls;lastBody=body;lastVelocity=velocity;body->velocity=*(const float*)velocity;
  }
  static auto s_velocity=NativeVelocity;
VELOCITY_HOOK
 }
}
using namespace Drivables;
static unsigned TotalCalls() {
 return actorCalls[0]+actorCalls[1]+bodyCalls[0]+bodyCalls[1]+velocityCalls;
}
static void Reset() {
 worldPresent=refsPresent=Racing::running=RaceRoad::enabled=RaceRoad::mainThread=true;
 thread=1;
 world.typeID=kFormType_TESWorldSpace;world.cell=&road;
 road.worldSpace=&world;road.stage=6;elsewhere.worldSpace=&otherWorld;
 player.refID=20;player.position={0,0,-336};
 s_playerSession={};s_playerSession.vehRefID=100;s_playerSession.hkWorldObj=(UInt8*)&bodies[0];
 for(unsigned i=0;i<kRacers;++i) {
  cars[i]={100+i,{1000,0,-336},&road,true};bodies[i]={};
  Racing::s_racers[i]={};Racing::s_racers[i].vehicle=100+i;
  if(i) {
   drivers[i-1].refID=200+i;Racing::s_racers[i].driver=200+i;
   s_aiSessions[i-1]={};s_aiSessions[i-1].vehRefID=100+i;
   s_aiSessions[i-1].hkWorldObj=(UInt8*)&bodies[i];s_aiSessions[i-1].aiNpc.refID=200+i;
  }
 }
 Racing::s_entrants=kRacers;
 auto& t=Racing::s_track;t.count=4;t.length=40000;
 t.points[0]={0,0,-336};t.points[1]={10000,0,-336};
 t.points[2]={10000,10000,-336};t.points[3]={0,10000,-336};
}
static void Dispatch(Actor* actor,bhkRigidBody* body,bool protectedBody,bool protectedActor) {
 static unsigned dispatch=0;++dispatch;
 LoadedAreaBound bound;unsigned moved=73;float reflected=-7.5f;
 auto before=TotalCalls();float height=body->height,velocity=body->velocity;
 auto actorHeight=actor->position.z;
 auto actorBefore0=actorCalls[0],actorBefore1=actorCalls[1];
 auto bodyBefore0=bodyCalls[0],bodyBefore1=bodyCalls[1];auto velocityBefore=velocityCalls;
 LoadedAreaFlightFix::WarpActorHook<0>(&bound,nullptr,actor);
 LoadedAreaFlightFix::WarpActorHook<1>(&bound,nullptr,actor);
 LoadedAreaFlightFix::WarpBodyHook<0>(&bound,nullptr,body,&moved);
 LoadedAreaFlightFix::WarpBodyHook<1>(&bound,nullptr,body,&moved);
 RaceRoad::VelocityHook(body,nullptr,&reflected);
 unsigned expected=(protectedBody ? 0 : 3)+(protectedActor ? 0 : 2);
 if(TotalCalls()!=before+expected) std::fprintf(stderr,"dispatch %u: native calls %u expected %u actor %lu body %td\n",dispatch,TotalCalls()-before,expected,actor->refID,body==&unrelatedBody ? -1 : body-bodies);
 assert(TotalCalls()==before+expected);
 if(protectedBody) { assert(body->height==height && body->velocity==velocity); }
 else {
  assert(bodyCalls[0]==bodyBefore0+1 && bodyCalls[1]==bodyBefore1+1 && velocityCalls==velocityBefore+1);
  assert(lastBody==body && lastMoved==&moved && lastVelocity==&reflected);
 }
 if(!protectedActor) { assert(lastActor==actor && actorCalls[0]==actorBefore0+1 && actorCalls[1]==actorBefore1+1); }
 else assert(actor->position.z==actorHeight);
}
static void PlayerPassesThrough() { Dispatch(&player,&bodies[0],false,false); }
int main() {
 Reset();Dispatch(&player,&bodies[0],true,true);assert(logCount==3);
 for(unsigned i=0;i<1000;++i) {
  Dispatch(&drivers[i%(kRacers-1)],&bodies[i%(kRacers-1)+1],true,true);
  Dispatch(&player,&bodies[0],true,true);
 }
 assert(logCount==3);
 Dispatch(&unrelatedActor,&unrelatedBody,false,false);
 RaceRoad::loadedActor=RaceRoad::loadedBody=true;
 Dispatch(&unrelatedActor,&unrelatedBody,true,true);
 RaceRoad::loadedActor=false;Dispatch(&unrelatedActor,&unrelatedBody,true,false);
 RaceRoad::loadedActor=true;RaceRoad::loadedBody=false;Dispatch(&unrelatedActor,&unrelatedBody,false,true);
 RaceRoad::loadedActor=false;
 Reset();s_playerSession.driving=false;PlayerPassesThrough();
 Reset();s_playerSession.driveActive=false;PlayerPassesThrough();
 Reset();s_playerSession.vehRefID=999;PlayerPassesThrough();
 Reset();s_playerSession.hkWorldObj=(UInt8*)&unrelatedBody;Dispatch(&player,&bodies[0],false,true);
 Reset();Racing::s_racers[0].remote=true;PlayerPassesThrough();
 Reset();Racing::s_racers[0].mounted=false;PlayerPassesThrough();
 Reset();Racing::s_racers[0].progress.dnf=true;PlayerPassesThrough();
 Reset();Racing::s_racers[0].progress.finished=true;Dispatch(&player,&bodies[0],true,true);
 Reset();Racing::running=false;PlayerPassesThrough();
 Reset();RaceRoad::enabled=false;PlayerPassesThrough();
 Reset();RaceRoad::mainThread=false;PlayerPassesThrough();
 Reset();road.stage=3;PlayerPassesThrough();
 Reset();road.stage=5;PlayerPassesThrough();
 Reset();world.cell=nullptr;PlayerPassesThrough();
 Reset();world.typeID=0;PlayerPassesThrough();
 Reset();worldPresent=false;PlayerPassesThrough();
 Reset();refsPresent=false;PlayerPassesThrough();
 Reset();cars[0].node=false;PlayerPassesThrough();
 Reset();cars[0].parentCell=nullptr;PlayerPassesThrough();
 Reset();cars[0].parentCell=&elsewhere;PlayerPassesThrough();
 Reset();cars[0].position.x=std::numeric_limits<float>::quiet_NaN();PlayerPassesThrough();
 Reset();cars[0].position={5000,5000,-336};PlayerPassesThrough();
 Reset();cars[0].position.z+=800;PlayerPassesThrough();
 Reset();cars[0].position.z-=800;PlayerPassesThrough();
 Reset();s_aiSessions[0].aiNpc.refID=999;Dispatch(&drivers[0],&bodies[1],true,false);
 Reset();s_aiSessions[0].driving=false;Dispatch(&drivers[0],&bodies[1],false,false);
 Reset();Racing::s_entrants=0;PlayerPassesThrough();
 for(unsigned rotor=0;rotor<2;++rotor) {
  Reset();Racing::running=RaceRoad::enabled=false;
  s_playerSession.cfg.fixedWing=!rotor;s_playerSession.flightAuthority=rotor;
  s_playerSession.vehRefID=100+rotor;
  auto logs=logCount;
  Dispatch(&player,&bodies[0],true,true);assert(logCount==logs+3);
  for(unsigned i=0;i<1000;++i) {
   Dispatch(&player,&bodies[0],true,true);
   Dispatch(&unrelatedActor,&unrelatedBody,false,false);
  }
  assert(logCount==logs+3);
  frame+=300;Dispatch(&player,&bodies[0],true,true);assert(logCount==logs+6);
  Dispatch(&unrelatedActor,&bodies[0],true,false);
  Dispatch(&player,&unrelatedBody,false,true);
  assert(!LoadedAreaFlightFix::KeepFlightActor(nullptr));
  assert(!LoadedAreaFlightFix::KeepFlightBody(nullptr));
  assert(!LoadedAreaFlightFix::KeepFlightVelocity(nullptr));
  thread=2;PlayerPassesThrough();thread=1;
  s_playerSession.driving=false;PlayerPassesThrough();s_playerSession.driving=true;
  s_playerSession.driveActive=false;PlayerPassesThrough();s_playerSession.driveActive=true;
  auto id=s_playerSession.vehRefID;s_playerSession.vehRefID=0;
  PlayerPassesThrough();s_playerSession.vehRefID=id;
  s_playerSession.hkWorldObj=nullptr;PlayerPassesThrough();
  s_playerSession.hkWorldObj=(UInt8*)&bodies[0];
  s_playerSession.hkLive=false;PlayerPassesThrough();
  s_playerSession.hkFollowLive=true;Dispatch(&player,&bodies[0],rotor,rotor);
  s_playerSession.hkLive=true;s_playerSession.hkFollowLive=false;
  s_playerSession.cfg.fixedWing=false;s_playerSession.flightAuthority=false;PlayerPassesThrough();
 }
 puts("PASS race and occupied plane/rotorcraft retain body/rider authority at all five native call sites; repeated interleaved updates; unrelated objects, missing bodies, worker thread, ended ownership and unloaded road pass through; per-site original arguments preserved; diagnostics bounded including frame zero");
}
'''
code = code.replace('SESSIONS', between(core, '\tinline VehicleSessionState* SessionForVehicle(', '\n\tinline bool AnySessionDriving('))
code = code.replace('OWNERSHIP', between(racing, '\tstatic bool KeepRoadVehicle(', '\n\tbool Activate('))
flight = (source_root / 'drivables/FlightBoundary.cpp').read_text()
access = (source_root / 'drivables/FlightBoundaryAccess.h').read_text()
flight_type = between(access, '\tstruct Flight', '\n\tbool ReadOwnedFlight')
bridge_end = '\n\tstatic SoundPlayback::Source CurrentSoundSource();' if 'VehicleHooks::InstallActivation(' in drivables else '\n\tstatic AnimData* __fastcall CreatureGetAnimationHook'
bridge = between(drivables, '\tbool LoadedAreaFlightFix::ReadOwnedFlight(', bridge_end)
bridge = bridge.replace('LoadedAreaFlightFix::ReadOwnedFlight', 'ReadOwnedFlight')
code = code.replace('FLIGHT_GATES', flight_type + '\n' + bridge + '\n' + between(flight, '\tenum Correction', '\n\ttemplate <UInt32 N>'))
code = code.replace('WARP_HOOKS', between(flight, '\ttemplate <UInt32 N>\n\tstatic void __fastcall WarpActorHook', '\n\tbool InitHooks()'))
code = code.replace('VELOCITY_HOOK', between(corridor, '\tstatic void __fastcall VelocityHook(', '\n\tstatic bool __fastcall BufferedHook('))
with TemporaryDirectory(prefix='race-boundary-') as temp:
    cpp = Path(temp) / 'test.cpp'
    exe = Path(temp) / 'test'
    cpp.write_text(code)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I' + str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
