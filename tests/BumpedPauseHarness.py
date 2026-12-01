"""Exercise the production pause gate before any bumped-body work."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/OneBody.cpp').read_text()
start = source.index('static void UpdateBumped(float dt)')
end = source.index('for (auto it = s_bumped.begin();', start)
gate = source[start:end]
fixture = r'''
#include "drivables/RestingVehicle.h"
#include <cassert>
#include <cstdio>
#include <map>
struct InterfaceManager {
 unsigned currentMode=1,pipBoyMode=0;
 static InterfaceManager* instance;
 static InterfaceManager* GetSingleton(){return instance;}
};
struct OSGlobals {
 bool freezeTime=false;
 static OSGlobals* instance;
 static OSGlobals* GetSingleton(){return instance;}
};
InterfaceManager ui;
OSGlobals os;
InterfaceManager* InterfaceManager::instance=&ui;
OSGlobals* OSGlobals::instance=&os;
struct BumpedSettle {
 float rest=0,age=0,report=0;
 Drivables::RestingVehicle::BumpedSupport support;
};
using UInt32=unsigned;
std::map<unsigned,BumpedSettle> s_bumped;
unsigned steps=0;
void Log(const char*,...){}
#include "drivables/WorldClockPolicy.h"
//the frame clock's gates over this fixture's singletons
namespace WorldClock {
 bool Held(){
  Drivables::WorldClockPolicy::Gates gates;
  gates.present=InterfaceManager::GetSingleton() && OSGlobals::GetSingleton();
  gates.mode=gates.present?InterfaceManager::GetSingleton()->currentMode:0;
  gates.pipBoy=gates.present?InterfaceManager::GetSingleton()->pipBoyMode:0;
  gates.freeze=gates.present && OSGlobals::GetSingleton()->freezeTime;
  gates.secondsPassed=1.f/60;
  return Drivables::WorldClockPolicy::GatesHold(gates);
 }
}
'''
checks = r'''
 ++steps;
 for(auto& entry:s_bumped) entry.second.age+=dt;
}
int main(){
 auto& bump=s_bumped[1];
 bump.age=6; bump.rest=.5f; bump.support.quiet=.5f;
 bump.support.applied=true; bump.support.root=123; bump.support.body=456;
 bump.support.valid=15;
 for(auto& rate:bump.support.rate) rate=3;
 ui.currentMode=2;
 for(unsigned i=0;i<6000;++i) UpdateBumped(1.f/60);
 assert(!steps && bump.age==6 && bump.rest==.5f && bump.support.quiet==.5f);
 assert(!bump.support.valid && bump.support.applied && bump.support.root==123 && bump.support.body==456);
 for(auto rate:bump.support.rate) assert(rate==0);
 s_bumped[2].support.valid=15;
 UpdateBumped(1.f/60);
 assert(!s_bumped[2].support.valid && !steps);
 ui.currentMode=1;
 UpdateBumped(1.f/60);
 assert(steps==1 && bump.age>6 && bump.age<6.02f);
 ui.pipBoyMode=2;
 UpdateBumped(1.f/60); assert(steps==1);
 ui.pipBoyMode=0; os.freezeTime=true;
 UpdateBumped(1.f/60); assert(steps==1);
 os.freezeTime=false; InterfaceManager::instance=nullptr;
 UpdateBumped(1.f/60); assert(steps==1);
 InterfaceManager::instance=&ui; OSGlobals::instance=nullptr;
 UpdateBumped(1.f/60); assert(steps==1);
 OSGlobals::instance=&os;
 UpdateBumped(1.f/60); assert(steps==2);
 std::puts("PASS: menu/freecam hold, first-frame gate, late arrivals, retained pose, fresh damping samples, no catch-up");
}
'''
with TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'pause.cpp'
    cpp.write_text(fixture + gate + checks)
    exe = Path(tmp) / 'pause'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-I', str(root),
                    str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
