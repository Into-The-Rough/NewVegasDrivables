"""exercise the production fall lookahead against the native ground-query contract."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "Drivables.cpp").read_text()
start = source.index("\tstatic HorseFall::LandingForecast HorseLandingForecast(")
end = source.index("\n\tstatic bool ProcessHorseFall(", start)
production = source[start:end]
fixture = r'''
#include <cassert>
#include <cstdio>
#include <limits>
#include "drivables/HorseFall.h"
using UInt32=unsigned;
struct NiVector3 {float x=0,y=0,z=0;};
struct TESObjectCELL {enum {kState_Attached=6};unsigned loadingStage=kState_Attached;bool IsAttached()const{return loadingStage==kState_Attached;}};
struct TESObjectREFR {};
struct Actor:TESObjectREFR {TESObjectCELL* parentCell=nullptr;};
struct PlayerCharacter:Actor {};
struct GroundProbePolicy {bool visualWheelSupport=false,suspensionShadow=false,parkedSupport=false;float axleZ=0,above=120,below=350;};
struct GroundContactTrace {unsigned busy=0,budget=0,invalid=0;};
enum {LAYER_CAMERAPICK=37};
Actor horse;PlayerCharacter player;TESObjectCELL cell;
unsigned calls=0,mode=0;
float lastY=0;
UInt32 VehicleFilterInfo(Actor* actor,unsigned layer){assert(actor==&horse && layer==37);return 123;}
bool ProbeGroundSelected(float x,float y,float z,UInt32 filter,float* ground,
 void* material,void* base,TESObjectREFR* ignoreA,TESObjectREFR* ignoreB,
 void* owner,void* body,NiVector3* normal,GroundContactTrace* trace,const GroundProbePolicy* policy){
 ++calls;
 assert(filter==123 && ignoreA==&horse && ignoreB==&player);
 assert(!material && !base && !owner && !body);
 assert(!policy->visualWheelSupport && !policy->suspensionShadow && !policy->parkedSupport);
 assert(policy->above==0 && policy->below>0);
 assert(x==0 && y>lastY);lastY=y;
 //10 m/s travel must look ahead, not sample the bridge we already left.
 assert(y>=10*70*HorseFall::kLandingLookahead/HorseFall::kLandingProbes-0.001f);
 if(mode==1)trace->busy=1;
 if(mode==2)trace->budget=1;
 if(mode==3)trace->invalid=1;
 *normal={0,0,1};
 if(mode==4)*ground=7.4f*70; //landing approximately 0.25s away
 else if(mode==5)*ground=9.5f*70-y; //descending slope recedes along the trajectory
 else if(mode==6)*ground=100; //deep canyon
 else if(mode==7)*ground=9.5f*70; //imminent hard impact still holds the pose
 else if(mode==8){*ground=z-10;normal->z=0;} //wall is not a landing
 else if(mode==9){*ground=std::numeric_limits<float>::quiet_NaN();}
 else return false; //a completed miss is open air
 return *ground>=z-policy->below && *ground<=z;
}
'''
tests = r'''
int main(){
 horse.parentCell=&cell;
 HorseFall::Sample sample;sample.valid=true;sample.position={0,0,10};sample.velocity={0,10,-8};
 auto check=[&](unsigned scenario,HorseFall::LandingForecast expected,unsigned count){
  mode=scenario;calls=0;lastY=0;
  assert(HorseLandingForecast(&horse,&player,sample)==expected);
  assert(calls==count);
 };
 check(0,HorseFall::kClear,3);
 for(unsigned scenario=1;scenario<=3;++scenario)check(scenario,HorseFall::kUnknown,1);
 check(4,HorseFall::kSoon,3);
 check(5,HorseFall::kClear,3);
 check(6,HorseFall::kClear,3);
 check(7,HorseFall::kSoon,1);
 check(8,HorseFall::kClear,3);
 check(9,HorseFall::kClear,3);
 cell.loadingStage=0;check(0,HorseFall::kUnknown,0);cell.loadingStage=6;
 sample.valid=false;check(0,HorseFall::kUnknown,0);sample.valid=true;
 sample.velocity.z=0;check(0,HorseFall::kUnknown,0);
 horse.parentCell=nullptr;check(0,HorseFall::kUnknown,0);
 std::puts("horse fall forecast: projected travel, slope, canyon, imminent impact, filtering and incomplete queries passed");
}
'''
with TemporaryDirectory() as folder:
    cpp = Path(folder) / "forecast.cpp"
    exe = Path(folder) / "forecast"
    cpp.write_text(fixture + production + tests)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-Wall", "-Wextra",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie",
                    "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
