"""Check that restoring the buried wreck publishes only an unloaded car's saved pose."""
import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/WorldVehicleRecovery.cpp').read_text()
source = source[source.index('namespace Drivables::WorldVehicleRecovery'):]
stubs = r'''
#include <cassert>
#include <cstdio>
using UInt32=unsigned;
struct NiVector3 {float x,y,z;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESObjectREFR {
 unsigned refID=1;bool deleted=false,disabled=true,loaded=false;
 NiVector3 position{27700,-59530,6000};
 bool IsDeleted(){return deleted;} bool GetDisabled(){return disabled;}
 void* GetRefNiNode(){return loaded?this:nullptr;}
};
static bool busy;
static unsigned moves,angles;
namespace Drivables {
constexpr unsigned kAddr_SetLocationOnReference=0x575830;
template<class R>R ThisCall(unsigned address,TESObjectREFR* ref,NiVector3* at){
 assert(address==kAddr_SetLocationOnReference&&!ref->loaded&&ref->disabled);
 ++moves;ref->position=*at;return R();
}
void SetAngleZ(TESObjectREFR*ref,float x,float y,float z){assert(!ref->loaded&&ref->disabled&&x==0&&y==0&&z==0);++angles;}
bool VehicleBusy(unsigned){return busy;}
void Log(const char*,...){}
}
'''
checks = r'''
int main(){
 using namespace Drivables::WorldVehicleRecovery;
 TESObjectREFR car;
 assert(!RecoverHighwayman(nullptr,true));
 assert(RecoverHighwayman(&car,false)&&moves==0&&angles==0);
 car.deleted=true; assert(!RecoverHighwayman(&car,true));car.deleted=false;
 car.disabled=false; assert(!RecoverHighwayman(&car,true));car.disabled=true;
 car.loaded=true; assert(!RecoverHighwayman(&car,true));car.loaded=false;
 busy=true;assert(!RecoverHighwayman(&car,true));busy=false;
 assert(moves==0&&angles==0);
 assert(RecoverHighwayman(&car,true)&&moves==1&&angles==1);
 assert(car.position.x==28000&&car.position.y==-58000&&car.position.z==6067);
 assert(car.disabled&&!car.loaded);
 puts("buried Highwayman: hidden/unloaded recovery and saved pose passed");
}
'''
with tempfile.TemporaryDirectory(prefix='highwayman-pose-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(stubs + source + checks)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *flags, str(path / 'test.cpp'), '-o', str(path / 'test')], check=True)
        subprocess.run([str(path / 'test')], check=True)
