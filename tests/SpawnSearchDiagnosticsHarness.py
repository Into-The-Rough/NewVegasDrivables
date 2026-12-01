"""Trace production placement without changing its query sequence or result."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/VehicleRecovery.cpp").read_text()


def block(marker):
    start = source.index(marker)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


types = source[source.index("\tstruct RecoveryTarget"):source.index("\n\tstatic bool RecoveryFloorAtDetailed")]
fixture = r'''
#include "dynamics/DynamicsCore.h"
#include "drivables/RecoveryHeuristic.h"
#include "src/SpawnSearchDiagnostics.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cfloat>
#include <cstdarg>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>
using UInt8=uint8_t; using UInt32=uint32_t; using SInt32=int32_t;
namespace RecoveryHeuristic=Drivables::RecoveryHeuristic;
namespace SpawnSearchDiagnostics=Drivables::SpawnSearchDiagnostics;
std::vector<std::string> logs;
void Log(const char* format,...) {
 char line[2048]; va_list args; va_start(args,format);
 int size=vsnprintf(line,sizeof(line),format,args); va_end(args);
 assert(size>=0 && size<(int)sizeof(line)); logs.emplace_back(line);
}
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct World {UInt32 refID=0xDA;};
struct Cell {UInt32 refID=0x123;World* worldSpace=nullptr;};
using TESObjectCELL=Cell;
World world; Cell cell{0x123,&world};
struct TESForm {bool IsActor(){return false;}};
struct TESObjectREFR {NiVector3 position;UInt32 refID=0x14;Cell* parentCell=&cell;TESForm* baseForm=nullptr;};
struct PlayerCharacter:TESObjectREFR {static PlayerCharacter* GetSingleton(){static PlayerCharacter p;return &p;}};
bool IsRecoveryParkedProxy(TESForm*){return false;}
struct GroundContactTrace {
 bool valid=false;UInt32 ownerRefID=0,ownerBaseID=0,layer=0,collisionType=1,motionType=5;
 int material=2;NiVector3 normal{0,0,1};void* body=nullptr;
};
struct hkpMotion {enum {kMotionType_FixedRigid=5};};
struct Config {bool tandemRear=false;float probeRear2X=0,dynamicsHalfTrack=66.985f,dynamicsCGHeight=43;};
float EffectiveDynamicsFrontDistance(const Config&){return 121.422f;}
float EffectiveDynamicsRearDistance(const Config&){return 121.422f;}
float EffectiveDynamicsHalfTrack(const Config& c,float){return c.dynamicsHalfTrack;}
constexpr float kRecoveryFloorTolerance=18,kRecoveryRaisedMinimumNormal=.55f,kRecoveryMaximumDistance=500;
constexpr float kRecoveryFallbackMaximumTilt=.24f,kRecoveryFallbackMaximumRoughness=18;
int s_playerSession=0;int* s_cur=nullptr;
namespace SceneQueries {struct Counters{UInt32 budget=0;};Counters Stats(){return {};}}
int scenario=0;unsigned probes=0;
std::vector<std::array<float,4>> queries;
std::vector<NiVector3> fleet;
float height(float,float y){
 if(scenario==13 || scenario==16)return 700;
 if(scenario==14)return -500;
 return 100+(scenario==1?y*.5f:0);
}
constexpr float kFleetMargin=20,kFleetHeightWindow=200;
float FootprintRadius(TESForm*){return 235;}
'''
fleet_at = block("static bool FleetAt(")
stubs = r'''
bool RecoveryFloorAtDetailed(TESObjectREFR*,float x,float y,float z,float* floor,UInt8* source){
 queries.push_back({0,x,y,z});*floor=height(x,y);
 *source=scenario==9?kRecoveryFloorTerrain:kRecoveryFloorNavmesh;
 if(scenario>=13){
  //0x6d9830 -> 0x697980 rejects a triangle more than 180 units from the input height.
  if(std::fabs(*floor-z)>180 || scenario==16)*source=kRecoveryFloorTerrain;
  if(scenario==15 && *source==kRecoveryFloorTerrain)*floor=-500;
  if(scenario==17){*floor=std::numeric_limits<float>::quiet_NaN();*source=kRecoveryFloorTerrain;}
 }
 return scenario!=3;
}
bool ProbeGround(float x,float y,float z,UInt32 filter,float* ground,int* material,TESForm** base,
 TESObjectREFR*,PlayerCharacter*,void*,void*,void*,GroundContactTrace* hit){
 assert(filter==37);queries.push_back({1,x,y,z});unsigned index=probes++%5;
 *ground=height(x,y)+(scenario==2&&index==4?50:0)+(scenario==10?50:0);
 *material=2;*base=nullptr;*hit={};hit->valid=scenario!=5;
 hit->ownerRefID=0x123456;hit->ownerBaseID=0x654321;hit->layer=1;
 hit->motionType=scenario==4?1:5;
 if(scenario==11)*ground=std::numeric_limits<float>::quiet_NaN();
 return hit->valid;
}
bool FleetOverlaps(const NiVector3& at,float,Cell*){
 queries.push_back({2,at.x,at.y,at.z});
 if(scenario>=12){
  if(scenario==12 && std::hypot(at.x,at.y-355)<2800)return true;
  for(auto& car:fleet){TESObjectREFR ref;ref.position=car;if(FleetAt(at,235,&cell,&ref))return true;}
 }
 return scenario==6 || (scenario==8 && at.x<300);
}
bool RecoveryBodyClear(float x,float y,float z,float,float,float,float,const Config&,UInt32,float){
 queries.push_back({3,x,y,z});return scenario!=7;
}
'''
production = "\n".join(block(marker) for marker in (
    "static RecoveryProbeReject ProbeRecoveryGround(",
    "static float RecoveryTraceDistance(",
    "static const char* RecoveryRejectStageName(RecoveryRejectStage stage)\n",
    "static const char* RecoveryProbeRejectName(RecoveryProbeReject reason)\n",
    "static void RecordRecoveryReject(",
    "static void CountRecoveryProbeReject(",
    "static bool RecoverySurfaceAt(",
    "bool FindClearGround(",
))
checks = r'''
bool Contains(const char* part){for(auto& line:logs)if(line.find(part)!=std::string::npos)return true;return false;}
struct Result {bool found;std::array<float,7> values;std::vector<std::array<float,4>> calls;};
Result Run(bool trace,float radius=1500,float searched=0) {
 logs.clear();queries.clear();probes=0;
 Config config;NiVector3 at{-9,-9,-9};float floor=-9,pitch=-9,roll=-9,plane=-9;
 bool found=FindClearGround(PlayerCharacter::GetSingleton(),config,37,{0,355,100},0,235,radius,
  {0,0,100},354,&at,&floor,&pitch,&roll,&plane,0,trace?0x29000AF3:0,searched);
 return {found,{at.x,at.y,at.z,floor,pitch,roll,plane},queries};
}
int main(){
 const char* reasons[]={"selected","collision-fit","collision-fit","navmesh","dynamic-support",
  "probe","fleet","body-blocked","selected","navmesh","raised","collision-fit"};
 for(scenario=0;scenario<12;++scenario){
  auto plain=Run(false);assert(!Contains("spawn search:"));
  auto traced=Run(true);
  assert(plain.found==traced.found && plain.values==traced.values && plain.calls==traced.calls);
  assert(traced.found==(scenario==0||scenario==8));
#if DRIVABLES_BUILD_MODE == 0
  assert(Contains("spawn search:") && Contains("spawn search end:"));
  assert(Contains((std::string("reason ")+reasons[scenario]).c_str()));
  assert(!Contains("reason pending"));
  if(scenario==1 || scenario==2){
   assert(Contains("fitted 1") && Contains("owner 00123456 base 00654321"));
   assert(Contains("probed 1 valid 1"));
  }
#else
  assert(!Contains("spawn search:"));
#endif
 }
 for(scenario=0;scenario<12;++scenario){
  auto plain=Run(false,4200,1500);
  auto traced=Run(true,4200,1500);
  assert(plain.found==traced.found && plain.values==traced.values && plain.calls==traced.calls);
  assert(traced.found==(scenario==0||scenario==8));
  for(auto& call:traced.calls)if(call[0]==2){
   float distance=std::hypot(call[1],call[2]-355);
   assert(distance>1540 && distance<4200.1f);
  }
#if DRIVABLES_BUILD_MODE == 0
  assert(Contains("omitted 0") && !Contains("reason pending"));
#endif
 }
 scenario=12;
 for(unsigned car=0;car<12;++car){
  assert(!Run(false).found);
  auto wide=Run(true,4200,1500);
  assert(wide.found);
  NiVector3 at{wide.values[0],wide.values[1],wide.values[2]};
  assert(std::hypot(at.x,at.y-355)>=2800);
  for(auto& previous:fleet)assert(std::hypot(at.x-previous.x,at.y-previous.y)>=490);
  fleet.push_back(at);
 }
 for(scenario=13;scenario<=14;++scenario){
  fleet.clear();
  for(unsigned car=0;car<12;++car){
   auto plain=Run(false), traced=Run(true);
   assert(plain.found && traced.found && plain.values==traced.values && plain.calls==traced.calls);
   NiVector3 at{traced.values[0],traced.values[1],traced.values[2]};
   assert(traced.values[3]==height(at.x,at.y));
   for(auto& previous:fleet)assert(std::hypot(at.x-previous.x,at.y-previous.y)>=490);
   for(auto& call:traced.calls)if(call[0]==2)assert(call[3]==height(call[1],call[2]));
   fleet.push_back(at);
  }
 }
 scenario=13;fleet={{0,355,100}};
 auto otherLevel=Run(true,0);
 assert(otherLevel.found && otherLevel.values[3]==700);
 scenario=15;fleet.clear();
 auto bridge=Run(true,0);
 assert(bridge.found && bridge.values[3]==100);
 for(auto& call:bridge.calls)if(call[0]==0)assert(call[3]==100);
 scenario=16;
 auto shell=Run(true);
 assert(!shell.found && probes==0);
 scenario=17;
 auto invalid=Run(true);
 assert(!invalid.found && probes==0);
 for(auto& call:invalid.calls)assert(std::isfinite(call[3]));
 logs.clear();
 {
  SpawnSearchDiagnostics::Search search(1);
  auto* first=search.Next(0,0,0,0);
  for(unsigned i=1;i<SpawnSearchDiagnostics::Search::kCapacity+2;++i)search.Next(1,i,0,0);
  if(first){first->reason="outer";first->samples[0].owner=0xABC;}
  {SpawnSearchDiagnostics::Search nested(2);auto* row=nested.Next(0,0,0,0);if(row)row->reason="nested";}
  if(first)assert(std::string(first->reason)=="outer" && first->samples[0].owner==0xABC);
 }
#if DRIVABLES_BUILD_MODE == 0
 assert(Contains(("captured "+std::to_string(SpawnSearchDiagnostics::Search::kCapacity)+" omitted 2").c_str()));
 assert(Contains("reason outer") && Contains("reason nested"));
#else
 assert(logs.empty());
#endif
 puts("spawn search: traced/untraced searches agree, distant and elevated repeated deliveries stay apart, bridge height preserved, missing navmesh and invalid height rejected, bounded capture and isolated lifetimes");
}
'''
with TemporaryDirectory(prefix="spawn-search-") as directory:
    cpp = Path(directory) / "trace.cpp"
    cpp.write_text(fixture + types + fleet_at + stubs + production + checks)
    for mode, flags in ((0, ["-O2"]), (1, ["-O2"]), (2, ["-O2"]),
                        (0, ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"])):
        binary = Path(directory) / "trace"
        subprocess.run(["g++", "-std=c++17", *flags, f"-DDRIVABLES_BUILD_MODE={mode}",
                        "-I", str(ROOT), str(cpp), str(ROOT / "src/SpawnSearchDiagnostics.cpp"),
                        "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
