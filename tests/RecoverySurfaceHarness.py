"""Exercise the production recovery survey against recorded and unsafe floor evidence."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/VehicleRecovery.cpp').read_text()
types = source[source.index('\tstruct RecoveryTarget'):source.index('\n\tstatic bool RecoveryFloorAtDetailed')]
probe = source[source.index('\tstatic RecoveryProbeReject ProbeRecoveryGround'):source.index('\n\tstatic float RecoveryTraceDistance')]
survey = source[source.index('\tstatic bool RecoverySurfaceAt'):source.index('\n\tstatic bool RecoveryRouteClear')]
fixture = r'''
#include "dynamics/DynamicsCore.h"
#include "drivables/RecoveryPolicy.h"
#include "drivables/RecoveryHeuristic.h"
#include "dynamics/RecoveryPlacement.h"
#include "src/SpawnSearchDiagnostics.h"
#include <cassert>
#include <cfloat>
#include <cstdio>
#include <cstdint>
#include <algorithm>
#include <cstring>
#include <string>
using UInt8=std::uint8_t; using UInt32=std::uint32_t; using SInt32=std::int32_t;
namespace RecoveryHeuristic = Drivables::RecoveryHeuristic;
namespace SpawnSearchDiagnostics = Drivables::SpawnSearchDiagnostics;
struct NiVector3 {float x=0,y=0,z=0;};
struct TESObjectREFR {NiVector3 position;};
struct TESForm {bool actor=false; bool IsActor(){return actor;}};
TESForm actorForm{true}, parkedForm;
bool IsRecoveryParkedProxy(TESForm* form){return form==&parkedForm;}
struct PlayerCharacter {static PlayerCharacter* GetSingleton(){static PlayerCharacter p;return &p;}};
struct GroundContactTrace {
 bool valid=true; unsigned collisionType=1,motionType=5,ownerRefID=0,ownerBaseID=0,layer=1;
 int material=9; NiVector3 normal{0,0,1}; void* body=nullptr;
};
struct hkpMotion {enum {kMotionType_FixedRigid=5};};
struct Config {bool tandemRear=false; float probeRear2X=0,front=55,rear=55,halfTrack=35;} s_cfg;
constexpr float kRecoveryFloorTolerance=18,kRecoveryRaisedMinimumNormal=.55f,kRecoveryMaximumDistance=500;
constexpr float kRecoveryFallbackMaximumTilt=.24f,kRecoveryFallbackMaximumRoughness=18;
float EffectiveDynamicsFrontDistance(const Config& c){return c.front;}
float EffectiveDynamicsRearDistance(const Config& c){return c.rear;}
float EffectiveDynamicsHalfTrack(const Config& c,float){return c.halfTrack;}
unsigned VehicleFilterInfo(TESObjectREFR*,unsigned){return 0;}
'''
stubs = r'''
float datum[5]={}, collision[5]={0,0,25.3f,0,0};
unsigned navCalls=0,probeCalls=0;
bool navAvailable=true; int failProbe=-1; bool moving=false;
RecoveryProbeReject failure=kRecoveryProbeMiss;
bool RecoveryFloorAtDetailed(TESObjectREFR*,float,float,float,float* floor,UInt8* source){
 unsigned i=navCalls++%5; *floor=datum[i==0?4:i-1]; *source=kRecoveryFloorTerrain; return navAvailable;
}
float lastRayFrom=0,lastRayTo=0;
bool terrainFallback=false;
bool ProbeGround(float,float,float z,UInt32,float* ground,int* material,TESForm** base,
 TESObjectREFR*,PlayerCharacter*,void*,void*,void*,GroundContactTrace* hit){
 unsigned i=probeCalls++%5; lastRayFrom=z+120; lastRayTo=z-350;
 *ground=collision[i]; *material=9; *base=nullptr;
 *hit={}; hit->normal.z=i==2?.97f:1; hit->motionType=moving?1:5;
 if ((int)i==failProbe) {
  if(failure==kRecoveryProbeMiss) {hit->valid=false;return false;}
  if(failure==kRecoveryProbeMaterial) *material=8;
  if(failure==kRecoveryProbeActor) *base=&actorForm;
  if(failure==kRecoveryProbeParked) *base=&parkedForm;
 }
 if(!std::isfinite(*ground) || *ground>lastRayFrom || *ground<lastRayTo) {
  if(terrainFallback && datum[i]<=lastRayFrom && datum[i]>=lastRayTo) *ground=datum[i];
  else {hit->valid=false;return false;}
 }
 return true;
}
template<class... T> void RecordRecoveryReject(T...){}
template<class... T> void Log(const char*,T...){}
void CountRecoveryProbeReject(RecoverySearchStats&,RecoveryProbeReject){}
'''
checks = r'''
int main(){
 TESObjectREFR vehicle; RecoveryTarget target;
 //the ground-attitude seat the stuck search and righting use, and the plain placement behind a fall
 auto survey=[&](bool righting,RecoveryPolicy::Pose at={0,0,13.3f,.266f}){
  RecoverySearchStats stats; navCalls=probeCalls=0;
  return RecoverySurfaceAt(&vehicle,PlayerCharacter::GetSingleton(),s_cfg,at.x,at.y,at.yaw,0,target,stats,
   righting?RecoveryPlacement::kMaximumTilt:kRecoveryFallbackMaximumTilt,
   kRecoveryFallbackMaximumRoughness*(righting?2:1),at.z,true,righting);};
 //recorded loop edge: one wheel on the ramp, the rest on the floor
 assert(!survey(false) && probeCalls==5);
 assert(survey(true) && std::fabs(target.floor-25.3f)<.001f);
 for (auto& z:collision) z=0;
 assert(survey(false) && target.floor==0);
 for (auto& z:collision) z=25.3f;
 assert(survey(false) && target.raisedFloor);
 collision[2]=100; assert(!survey(false));
 //the ground-attitude seat allows a driven rut, the clearance cast is what refuses a rock
 collision[2]=200; assert(!survey(true));
 {
  //a twisted footprint: one diagonal up, the other down, the plane through them flat
  const float twist[5]={10,-10,-10,10,0};
  for(unsigned i=0;i<5;++i) collision[i]=twist[i];
  assert(survey(true) && std::fabs(target.wheelResidual-10)<.01f && std::fabs(target.pitch)<.001f);
 }
 for (auto& z:collision) z=0;
 navAvailable=false; assert(!survey(true)); navAvailable=true;
 failProbe=2;
 for (auto rejected:{kRecoveryProbeMiss,kRecoveryProbeMaterial,kRecoveryProbeActor,kRecoveryProbeParked}){
  failure=rejected; assert(!survey(true));
 }
 failProbe=-1; moving=true; assert(!survey(true)); moving=false;
 collision[2]=std::numeric_limits<float>::quiet_NaN(); assert(!survey(true));
 {
  //a beached kart, long and wide, nose up a 20 degree ramp
  s_cfg.front=s_cfg.rear=121.422f; s_cfg.halfTrack=66.985f;
  vehicle.position={37324,-3134.2f,5285.5f};
  const float logged[5]={5304.9f,5283.3f,5270.4f,5237.8f,5243.3f};
  for(unsigned i=0;i<5;++i) datum[i]=collision[i]=logged[i];
  assert(survey(true,{37324,-3134.2f,5285.5f,5.755f}) && probeCalls==5 && std::fabs(target.floor-5304.9f)<.01f);
  vehicle.position={0,0,100};
  auto slope=[&](float actual){
   for(unsigned i=0;i<5;++i){
    datum[i]=100+(i<2?34:i<4?-34:0);
    collision[i]=100+(i<2?actual:i<4?-actual:0);
   }
   return survey(true,{0,0,100,0});
  };
  assert(slope(20) && probeCalls==5);
  //a 16 degree ramp a car can be righted onto is ground it can be moved onto
  assert(slope(34) && probeCalls==5);
  assert(!slope(90) && probeCalls==5);
  for(auto& z:datum) z=100;
  for(auto& z:collision) z=100;
  collision[4]=130;
  assert(!survey(false,{0,0,100,0}));
  for(unsigned invalid:{0u,4u}){
   for(auto& z:datum) z=100;
   for(auto& z:collision) z=100;
   datum[invalid]=std::numeric_limits<float>::quiet_NaN();
   assert(!survey(true,{0,0,100,0}) && probeCalls==0);
  }
  s_cfg={}; vehicle.position.z=0;
 }
 {
  //chet's logged rollover: terrain at -184, road at 459, vehicle at 460.6.
  vehicle.position.z=460.6f; terrainFallback=true;
  for(auto& z:datum) z=-184;
  for(auto& z:collision) z=459;
  RecoveryTarget target; RecoverySearchStats stats;
  auto destination=[&](){navCalls=probeCalls=0;return RecoverySurfaceAt(&vehicle,
   PlayerCharacter::GetSingleton(),s_cfg,0,0,0,0,target,stats,.24f,18);};
  assert(destination() && target.floor==459 && target.raisedFloor);
  assert(lastRayFrom>459 && lastRayTo>-184);
  //missing road must fail, even with valid terrain beneath it.
  for(auto& z:collision) z=-184;
  assert(!destination());
  //a lower road stays lower; the other deck is outside the ray.
  vehicle.position.z=-172;
  for(auto& z:collision) z=459;
  assert(destination() && target.floor==-184);
  //ordinary sloped road support remains usable around the current height.
  vehicle.position.z=460.6f;
  for(unsigned i=0;i<5;++i) {collision[i]=459+(i<2?5:i<4?-5:0);datum[i]=collision[i]-643;}
  assert(destination() && target.floor==464);
 }
 puts("recovery surface: recorded mixed ramp edge seats with the ground's attitude but is no plain placement; coherent floors, static support, standable slope up to the righting limit, material and complete evidence remain required");
}
'''
with TemporaryDirectory() as directory:
    cpp = Path(directory) / 'surface.cpp'
    cpp.write_text(fixture + types + stubs + probe + survey + checks)
    for flags, name in ((['-O2', '-Wall', '-Wextra', '-Werror'], 'release'),
                        (['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'], 'sanitized')):
        binary = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
