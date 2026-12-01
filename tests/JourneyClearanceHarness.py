"""Exercise the production boarding/exit query against engine-operation doubles."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/JourneyNavigation.cpp").read_text()
def block(text, signature):
    start = text.index(signature)
    end = text.index("{", start) + 1
    depth = 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]

source = "\n".join(block(source, name) for name in ("static bool ClearTo(", "bool BoardingClear(", "bool DismountClear("))
query = (root / "drivables/FlightQuery.h").read_text()
params = query[query.index("\tstruct Params"):query.index("\n\t//pipeline hkpCdPoint")]
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
using UInt32=unsigned;using UInt8=unsigned char;using SInt32=int;
struct NiVector3{float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiAVObject{};
struct TESForm{unsigned refID=0;};
struct TESObjectREFR:TESForm{TESForm*baseForm=nullptr;NiVector3 position;};
struct Actor:TESObjectREFR{};
struct hkMatrix3x4{hkMatrix3x4()=default;explicit hkMatrix3x4(const hkMatrix3x4&)=default;};
struct hkpRigidBody{struct{struct{struct{hkMatrix3x4 rotation;}transform;}motionState;}motion;};
#include "dynamics/FlightShellTypes.h"
namespace FlightQuery{
''' + params + r'''
}
#include "drivables/JourneyPair.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/AiRideEnd.h"
TESObjectREFR*bike=nullptr;Actor*actor=nullptr;hkpRigidBody body;
unsigned epoch=1,casts=0,probes=0;
bool supported=true,bodyReady=true,queryReady=true,driving=true;
float rise=0;FlightShell::CastResult castResult;
FlightShell::CastRequest request;
std::function<void()> onGround,onCast,onExit;
void Run(std::function<void()>&f){if(f){auto c=f;f={};c();}}
namespace FlightQuery{
 bool Execute(TESObjectREFR*,const FlightShell::CastRequest&r,FlightShell::CastResult&out,const Params&p){
 ++casts;request=r;assert(p.rotation&&p.parkedRighting&&p.strictRecovery&&p.excludeRefID[0]==1&&p.excludeRefID[1]==2);
 out=castResult;Run(onCast);return queryReady;}
}
namespace Drivables{
 struct Config{unsigned livingMount=0;};
 unsigned VehicleFilterInfo(TESObjectREFR*,unsigned){return 37;}
 UInt8*HkResolveBody(TESObjectREFR*,UInt8**,NiAVObject**){return bodyReady?(UInt8*)&body:nullptr;}
 namespace JourneyPair{
 Identity Capture(unsigned id,unsigned base){return {id,base,epoch,id==1?bike:actor};}
 TESObjectREFR*Resolve(const Identity&i){return i.world==epoch?i.pointer:nullptr;}
 }
 namespace SceneQueries{
 bool ProbeGroundSelected(const Context&,const GroundRequest&r,const GroundOutputs&out){
 ++probes;assert(r.ignoreA==bike&&r.ignoreB==actor);*out.height=probes%2?0:rise;
 *out.normal={0,0,1};Run(onGround);return supported;}
 }
 namespace RideNavigationAccess{
 SceneQueries::Context GroundContext(){return {};}
 Vehicle ReadVehicle(unsigned){Vehicle v;v.found=true;v.driving=driving;return v;}
 }
 namespace AiRideEnd{
 Exit Place(Actor*,TESObjectREFR*,const Config&,const NiVector3&,float,bool,bool,bool other){Run(onExit);return {{other?120.f:-120.f,0,5},0,false};}
 }
 namespace JourneyNavigation{
 struct Refusal{const char* why="";unsigned ref=0;};
 bool DismountClear(TESObjectREFR*,Actor*,const Config&,Refusal* refusal=nullptr,bool otherSide=false);
'''
checks = r'''
}}
int main(){using namespace Drivables::JourneyNavigation;
 TESForm base;TESObjectREFR b;Actor a;b.refID=1;a.refID=2;b.baseForm=a.baseForm=&base;
 bike=&b;actor=&a;b.position={0,0,20};a.position={100,0,5};Drivables::Config config;
 auto reset=[](){++epoch;casts=probes=0;supported=bodyReady=queryReady=driving=true;
 rise=0;castResult={};castResult.valid=true;};
 reset();assert(BoardingClear(&b,&a,config)&&casts==1&&probes==2);
 assert(request.startPos.z==30&&request.endPos.z==30);
 reset();assert(DismountClear(&b,&a,config)&&request.endPos.x==-120);
 reset();assert(DismountClear(&b,&a,config,nullptr,true)&&request.endPos.x==120);
 reset();supported=false;assert(!BoardingClear(&b,&a,config)&&casts==0);
 reset();rise=80;assert(!BoardingClear(&b,&a,config)&&casts==0);
 reset();bodyReady=false;assert(!BoardingClear(&b,&a,config)&&casts==0);
 reset();queryReady=false;assert(!BoardingClear(&b,&a,config));
 reset();castResult.startOverlap=true;assert(!BoardingClear(&b,&a,config));
 reset();castResult.hasObstruction=true;assert(!BoardingClear(&b,&a,config));
 reset();castResult.trafficVeto=true;assert(!BoardingClear(&b,&a,config));
 reset();castResult.rejectMask=FlightShell::kReject_ClutterRoot;assert(!BoardingClear(&b,&a,config));
 reset();onGround=[](){++epoch;};assert(!BoardingClear(&b,&a,config)&&casts==0&&probes==1);
 reset();onCast=[](){++epoch;};assert(!BoardingClear(&b,&a,config));
 reset();onExit=[](){++epoch;};assert(!DismountClear(&b,&a,config)&&casts==0);
 reset();driving=false;assert(!DismountClear(&b,&a,config)&&casts==0);
 //a living mount has no hull to sweep: its ground still has to hold, the cast is never made
 config.livingMount=1;
 reset();bodyReady=false;assert(BoardingClear(&b,&a,config)&&casts==0&&probes==2);
 reset();assert(DismountClear(&b,&a,config)&&casts==0&&probes==2);
 reset();supported=false;assert(!DismountClear(&b,&a,config)&&casts==0);
 {Refusal held;reset();supported=false;assert(!DismountClear(&b,&a,config,&held)&&std::strstr(held.why,"ground"));}
 {Refusal held;reset();driving=false;assert(!DismountClear(&b,&a,config,&held)&&std::strstr(held.why,"not being ridden"));}
 reset();rise=80;assert(!BoardingClear(&b,&a,config)&&casts==0);
 config.livingMount=0;
 puts("journey clearance contracts passed");}
'''
with TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp) / "test.cpp", Path(tmp) / "test"
    cpp.write_text(fixture + source + checks)
    for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-multichar",
                        *flags, "-I", str(root), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
