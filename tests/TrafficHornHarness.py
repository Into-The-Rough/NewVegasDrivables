"""Exercise traffic horn timing, eligibility and audio source lifetime."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = '\n'.join(line for line in (root / 'src/TrafficHorn.cpp').read_text().splitlines()
                   if not line.startswith('#include'))
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include "src/TrafficHorn.h"
using UInt32 = uint32_t;
#include "audio/SoundPlayback.h"
struct NiVector3 { float x = 1, y = 2, z = 3; NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){} };
struct TESForm {
 uint32_t refID = 3; bool actor = false, reference = true;
 bool IsActor() const { return actor; }
 bool GetIsReference() const { return reference; }
};
struct TESObjectREFR : TESForm {
 NiVector3 position;
 bool deleted = false, disabled = false;
 bool IsDeleted() const { return deleted; }
 bool GetDisabled() const { return disabled; }
} vehicle, ahead, walker;
TESForm plain;
template<size_t N> void strcpy_s(char (&to)[N], const char* from) { assert(strlen(from)<N); strcpy(to,from); }
unsigned plays=0, lookups=0; bool exists=true, profiled=true, mutate=false; float gain=.5f;
std::string heard; NiVector3 position;
namespace Drivables {
 struct Config { bool livingMount=false,boat=false,fixedWing=false; char sndHorn[96]="horn.wav"; float hornDb=-6; } config;
 TrafficHorn::State state;
 bool SoundDisabled(const char* path) { return !*path || !strcmp(path,"none"); }
 TESObjectREFR* ResolveVehicleRef(uint32_t id) { ++lookups; return exists && id==42 ? &ahead : nullptr; }
 TESForm* LookupForm(uint32_t id) { return id==44 ? static_cast<TESForm*>(&walker) : id==45 ? &plain : nullptr; }
 Config* ProfileForVehicle(TESObjectREFR*) { return profiled ? &config : nullptr; }
 void Log(const char*, ...) {}
 bool UsesRotorcraftPresentation(const Config&){return false;}
 float EffectiveDynamicsFrontDistance(const Config&){return 150;}
 float EffectiveDynamicsHalfTrack(const Config&,float){return 60;}
 UInt32 VehicleFilterInfo(TESObjectREFR*,unsigned){return 37;}
 UInt32 RideDriverForVehicle(UInt32){return 7;}
 UInt32 RideVehicleForDriver(UInt32 id){return id==43?42:0;}
 unsigned casts=0; UInt32 hit=42;bool complete=true,changed=false,changeInQuery=false;
 namespace PatrolRoads {
 bool available=false; UInt32 blocker=0;
 bool TakeObstruction(UInt32,UInt32& out){out=blocker;return available;}
 }
 namespace RideContinuation {struct Token{};Token Capture(){return {};}bool Current(Token){return !changed;}}
 namespace RideNavigationAccess {int RayContext(){return 0;}}
 namespace SceneQueries {
 struct RayRequest {NiVector3 from,to;UInt32 filter;bool skip;UInt32 ignoreA,ignoreB;};
 struct RayOutputs {float* fraction;UInt32* ownerRefID=nullptr;bool* complete=nullptr;};
 bool ProbeRay(int,const RayRequest& r,const RayOutputs& out){
  assert(r.skip&&r.ignoreA==3&&r.ignoreB==7);assert(r.to.y-r.from.y<=500.01f);
  ++casts;*out.fraction=.4f;*out.ownerRefID=hit;*out.complete=complete;
  if(changeInQuery)changed=true;return hit!=0;
 }
 }
 namespace SoundPlayback {
  float ListenerGainTo(const NiVector3&) { return gain; }
  void PlayOneShotVol(const Source& source, const char* path, float volume, const NiVector3* at) {
   assert(source.ai && !source.playerBank && source.vehicleID==3);
   //the profile's horn level, -6 dB
   assert(volume>.5011f && volume<.5013f && source.bankGain==.5f);
   if(mutate) { config={}; strcpy(config.sndHorn,"changed.wav"); vehicle={}; vehicle.position={9,9,9}; state={}; }
   heard=path; position=*at; ++plays;
  }
  void PlayRandomFromFolder(const Source& source, const char* path, float volume, const NiVector3* at, bool vary) {
   assert(!vary); PlayOneShotVol(source,path,volume,at);
  }
 }
}
'''
checks = r'''
using namespace Drivables;
void Fresh() { state={};config={};vehicle={};ahead={};walker={};walker.actor=true;walker.refID=44;plain={};plain.actor=true;plain.reference=false;plain.refID=45;plays=lookups=0;exists=profiled=true;mutate=false;gain=.5f;heard.clear();PatrolRoads::available=false;PatrolRoads::blocker=0;casts=0;hit=42;complete=true;changed=changeInQuery=false; }
void Tick(float seconds, unsigned blocker=42, float dt=.05f) {
 for(int i=0;i<int(std::round(seconds/dt));++i) TrafficHorn::Update(state,&vehicle,config,blocker,dt);
}
void Observe(float seconds,bool enabled=true,float speed=0){
 for(int i=0;i<int(std::round(seconds/.05f));++i)TrafficHorn::Observe(state,&vehicle,config,0,speed,enabled,.05f);
}
int main() {
 for(float dt : {1.f/30,1.f/75,1.f/144}) {
  Fresh();Tick(2,42,dt);assert(!plays&&!lookups);
  Tick(2,42,dt);assert(plays==1&&heard=="horn.wav");
  Tick(10,42,dt);assert(plays==1);
  Tick(6,42,dt);assert(plays==2);
 }
 Fresh();Tick(2);Tick(.1f,0);Tick(2);assert(!plays);Tick(2);assert(plays==1);
 Fresh();Tick(2);Tick(.1f,99);Tick(2);assert(!plays);Tick(2);assert(plays==1);
 Fresh();Tick(4);Tick(.1f,0);Tick(4);assert(plays==1);
 Fresh();Tick(30,0);assert(!plays&&!lookups);
 Fresh();profiled=false;Tick(30);assert(!plays&&lookups<=10);
 Fresh();exists=false;Tick(30);assert(!plays);
 Fresh();ahead.disabled=true;Tick(30);assert(!plays);
 Fresh();ahead.deleted=true;Tick(30);assert(!plays);
 Fresh();vehicle.disabled=true;Tick(30);assert(!plays);
 Fresh();vehicle.deleted=true;Tick(30);assert(!plays);
 Fresh();config.livingMount=true;Tick(30);assert(!plays&&!lookups);
 Fresh();strcpy(config.sndHorn,"none");Tick(30);assert(!plays&&!lookups);
 Fresh();gain=0;Tick(30);assert(!plays);
 //a living thing in the way is hooted at as a vehicle is, with no profile of its own, never one gone or a form that is no reference
 Fresh();Tick(4,44);assert(plays==1&&heard=="horn.wav");
 Fresh();profiled=false;Tick(4,44);assert(plays==1);
 Fresh();walker.disabled=true;Tick(30,44);assert(!plays);
 Fresh();walker.deleted=true;Tick(30,44);assert(!plays);
 Fresh();walker.actor=false;Tick(30,44);assert(!plays);
 Fresh();Tick(30,45);assert(!plays);
 Fresh();TrafficHorn::Update(state,&vehicle,config,42,1000);assert(!plays&&state.waiting<=.25f);
 Fresh();TrafficHorn::Update(state,&vehicle,config,42,std::numeric_limits<float>::quiet_NaN());assert(!state.waiting);
 TrafficHorn::Update(state,nullptr,config,42,.1f);assert(!state.blocker);
 Fresh();mutate=true;Tick(4);assert(plays==1&&heard=="horn.wav"&&position.x==1&&position.y==2&&position.z==3);
 Fresh();strcpy(config.sndHorn,"horns\\");Tick(4);assert(plays==1&&heard=="horns\\");
 Fresh();PatrolRoads::available=true;PatrolRoads::blocker=42;hit=0;Observe(4);assert(plays==1&&!casts);
 Fresh();PatrolRoads::available=true;Observe(4);assert(!plays&&!casts);
 Fresh();PatrolRoads::available=true;PatrolRoads::blocker=42;Observe(2);
 PatrolRoads::blocker=0;Observe(.05f);assert(!state.waiting);PatrolRoads::blocker=42;Observe(2);assert(!plays);
 PatrolRoads::blocker=99;Observe(.05f);assert(state.waiting<=.05f);
 Fresh();PatrolRoads::available=true;PatrolRoads::blocker=42;Observe(2);
 PatrolRoads::available=false;hit=0;Observe(.05f);assert(!state.waiting&&casts==6);
 Fresh();PatrolRoads::available=true;PatrolRoads::blocker=42;Observe(4,false);assert(!plays&&!casts);
 Fresh();PatrolRoads::available=true;PatrolRoads::blocker=42;Observe(4,true,3);assert(!plays&&!casts);
 Fresh();Observe(4);assert(plays==1&&casts<=48);
 Fresh();Observe(4,false);assert(!plays&&!casts);
 Fresh();Observe(4,true,3);assert(!plays&&!casts);
 Fresh();hit=43;Observe(4);assert(plays==1);
 Fresh();hit=44;Observe(4);assert(plays==1);
 Fresh();hit=0;Observe(4);assert(!plays&&casts<=48);
 Fresh();profiled=false;Observe(4);assert(!plays);
 Fresh();Observe(2);complete=false;Observe(4);assert(!plays&&casts<=50&&!state.waiting);
 Fresh();changeInQuery=true;TrafficHorn::Observe(state,&vehicle,config,0,0,true,.05f);assert(casts==1&&!plays&&!state.waiting);
 Fresh();Observe(2);Observe(.1f,false);Observe(2);assert(!plays);
 puts("traffic horns: wait, cooldown, blocker changes, vehicle eligibility, living things, silence and audio snapshots passed");
}
'''
with TemporaryDirectory() as folder:
    cpp = Path(folder) / 'horn.cpp'
    binary = Path(folder) / 'horn'
    cpp.write_text(fixture + source + checks)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)

nav=(root/'drivables/RideNavigation.cpp').read_text()
observe=nav.index('TrafficHorn::Observe(')
assert nav.index('if (Racing::Controls(')<observe<nav.index('if (ride.source == kRide_Journey)')<nav.index('UInt32 column = 0;')
assert 'RideContinuation::Current(continuation)' in nav[observe:nav.index('if (ride.source == kRide_Journey)')]
assert 'TrafficHorn::' not in (root/'drivables/PatrolRoads.cpp').read_text()
print('common horn wiring covers journey, patrol, wander and follow before the convoy pace cap')
