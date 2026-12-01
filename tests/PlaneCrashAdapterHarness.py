"""Exercise production contact publication and health wiring without launching FNV."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
plane = (root / 'drivables/Plane.cpp').read_text()
drivables = (root / 'Drivables.cpp').read_text()

def extract(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 1
    for end in range(brace + 1, len(source)):
        depth += (source[end] == '{') - (source[end] == '}')
        if not depth:
            return source[start:end + 1]
    raise AssertionError(signature)

source = r'''
#include "dynamics/PlaneCrash.h"
#include "dynamics/PlaneArcade.h"
#include "dynamics/PlaneEffects.h"
#include "dynamics/PlaneEngine.h"
#include "dynamics/PlaneNavigation.h"
#include "dynamics/PlaneFeedback.h"
#include "dynamics/PlaneStunts.h"
#include "dynamics/PlaneAim.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <limits>
using UInt32=unsigned;
using namespace PlaneDynamics;
constexpr unsigned kCapacity=64;
struct Saved {};
struct Effects {};
unsigned frame=1;
UInt32 DrivablesFrame(){return frame;}
'''
source += 'const Aircraft& SpecFor(unsigned){return PlaneSpec::kSmallPlane;}\n'
source += extract(plane, 'struct Takeoff {') + ';\n'
source += extract(plane, 'struct Entry {') + ';\nstatic Entry s_entries[kCapacity];\n'
source += extract(plane, 'static Entry* EntryFor(') + '\n'
source += extract(plane, 'void ReportContact(') + '\n'
source += r'''
struct TESObjectREFR {unsigned refID=20;};
struct {bool fixedWing=true;float crashDamageMult=.04f;} s_cfg;
float s_fCollVel=100,health=1600;
bool s_engineOn=true;
float s_engStartTimer=0;
unsigned cuts=0,logs=0;
bool destroy=false;
namespace OneBody {float Health(unsigned id){assert(id==20);return health;}}
namespace Plane {
 PlaneCrash::Result result;
 bool failed=false;
 bool EnginesFailed(unsigned){return failed;}
 PlaneCrash::Result Step(TESObjectREFR*,float,float){return result;}
}
float VehicleBaseHealth(TESObjectREFR*){return 1600;}
void EngineCut(const char*){++cuts;s_engineOn=false;s_engStartTimer=0;}
bool DamageVehicle(TESObjectREFR* ref,float amount){health-=amount;if(destroy)delete ref;return true;}
template<class... A>void Log(const char*,A...){++logs;}
bool VehicleStep(TESObjectREFR* veh,float dt,float serviceBrake) {
'''
source += extract(drivables[drivables.index('static bool VehicleStep('):], 'if (s_cfg.fixedWing)')
source += r'''
 return true;
}
int main(){
 ReportContact(20,100,38.9f);assert(!EntryFor(20,false));
 Entry* entry=EntryFor(20);
 ReportContact(20,100,13.46f);ReportContact(20,100,6.81f);
 assert(entry->contactSpeed==13.46f&&entry->contactFrame==frame&&entry->contactBody==100);
 ReportContact(20,100,std::numeric_limits<float>::quiet_NaN());ReportContact(20,0,40);
 assert(entry->contactSpeed==13.46f);
 ++frame;ReportContact(20,100,6.81f);assert(entry->contactSpeed==6.81f);
 ReportContact(20,200,5);assert(entry->contactBody==200&&entry->contactSpeed==5);
 TESObjectREFR ref;PlaneCrash::State crash;
 Plane::result=PlaneCrash::Advance(crash,{},13.46f,0,true,.016f);
 VehicleStep(&ref,.016f,0);float first=health;
 assert(first<1250&&first>1200&&cuts==0&&s_fCollVel==0&&logs==1);
 Plane::result=PlaneCrash::Advance(crash,{},13.46f,0,true,.016f);
 VehicleStep(&ref,.016f,0);assert(health==first&&logs==1);
 Plane::result=PlaneCrash::Advance(crash,{},20,0,true,.016f);
 VehicleStep(&ref,.016f,0);assert(health<600&&cuts==1&&logs==2);
 Plane::result=PlaneCrash::Advance(crash,{},38.9f,0,true,.016f);
 destroy=true;VehicleStep(new TESObjectREFR,.016f,0);
 assert(std::fabs(health)<.001f&&cuts==1&&logs==3);
 health=1600;destroy=false;s_cfg.crashDamageMult=0;
 Plane::result={1,38.9f,true};VehicleStep(&ref,.016f,0);assert(health==1600&&cuts==1);
 Plane::result={};Plane::failed=true;s_engineOn=true;
 VehicleStep(&ref,.016f,0);assert(health==1600&&cuts==2&&!s_engineOn);
 VehicleStep(&ref,.016f,0);assert(cuts==2);
 puts("PASS production plane adapter: contact peaks/identity/frame, absent refs, invalid speed, incremental health damage, engine cut, zero multiplier and post-damage lifetime");
}
'''
with tempfile.TemporaryDirectory(prefix='plane-crash-adapter-') as directory:
    cpp = Path(directory) / 'adapter.cpp'
    exe = Path(directory) / 'adapter'
    cpp.write_text(source)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-no-pie', '-I' + str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
