"""Exercise production instrument lifetime and telemetry at native scene boundaries."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'build/road_instrument_runtime'
WORK.mkdir(parents=True, exist_ok=True)
source = (ROOT/'drivables/RoadInstruments.h').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#'))
prefix = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include "drivables/RoadInstrumentPolicy.h"
using UInt32=uintptr_t;
struct NiFixedString {const char* name;static NiFixedString Intern(const char* value){return {value};}};
struct NiMatrix33 {float x=0;bool operator==(const NiMatrix33& other)const{return x==other.x;}};
struct NiUpdateData {bool updateControllers=false;};
static unsigned searches=0,transforms=0,logs=0,fuelReads=0;
struct NiAVObject {
 enum {kNiFlag_Hidden=1};unsigned m_flags=1;
 struct {NiMatrix33 rotate;} m_transformLocal;
 std::map<std::string,NiAVObject*> children;
 NiAVObject* GetObjectByName(NiFixedString* name){++searches;auto i=children.find(name->name);return i==children.end()?nullptr:i->second;}
 void SetHidden(bool value){m_flags=value?m_flags|1:m_flags&~1;}
 void UpdateDownwardPass(const NiUpdateData& update,unsigned flags){assert(!update.updateControllers&&!flags);++transforms;}
};
struct TESObjectREFR {UInt32 refID;NiAVObject* root;NiAVObject* GetRefNiNode(){return root;}};
namespace Drivables {
struct Config {int fuelOn=1;float fuelCap=40;};
namespace DashboardRuntime {struct Frame {const Config& config;UInt32 vehicleID;float speed,rpm;float throttle=0;};}
static TESObjectREFR* live=nullptr;
static TESObjectREFR* ResolveVehicleRef(UInt32 id){return live&&live->refID==id?live:nullptr;}
namespace DashboardAccess {static float HealthPercent(TESObjectREFR*){return 75;}static float Fuel(UInt32 id,const Config&){assert(live&&id==live->refID);++fuelReads;return 10;}}
static constexpr UInt32 kAddr_MatrixFromEuler=0xA59540;
static void ThisCall(UInt32 address,NiMatrix33* out,float x,float y,float z){assert(address==kAddr_MatrixFromEuler&&y==0&&z==0);out->x=x;}
static void Log(const char*,...){++logs;}
}
'''
checks = r'''
using namespace Drivables;
int main(){
 Config config;DashboardRuntime::Frame frame{config,1,70,700};
 NiAVObject corvega,desoto,plain,speed,rpm,fuel,oldSpeed,oldRpm,oldFuel;
 corvega.children={{"CorvegaDialSpeed",&speed},{"CorvegaDialRpm",&rpm},{"CorvegaDialFuel",&fuel}};
 desoto.children={{"DeSotoDialSpeed",&oldSpeed},{"DeSotoDialRpm",&oldRpm},{"DeSotoDialFuel",&oldFuel}};
 TESObjectREFR vehicle{1,&corvega};live=&vehicle;
 RoadInstruments::Update(&vehicle,0,frame);
 assert(logs==1&&transforms==3&&fuelReads==1);
 assert(!(speed.m_flags&1)&&!(rpm.m_flags&1)&&!(fuel.m_flags&1));
 auto expected=RoadInstrumentPolicy::Read(frame.speed,frame.rpm,.25f);
 assert(speed.m_transformLocal.rotate.x==-expected.angle[0]);
 assert(rpm.m_transformLocal.rotate.x==-expected.angle[1]);
 assert(fuel.m_transformLocal.rotate.x==-expected.angle[2]);
 auto previous=searches;
 for(int i=0;i<4;++i)RoadInstruments::Update(&vehicle,.01f,frame);
 assert(searches==previous);
 RoadInstruments::Update(&vehicle,.05f,frame);
 assert(searches==previous+3&&transforms==3&&logs==1);
 frame.speed=-140;frame.rpm=3000;config.fuelOn=0;
 RoadInstruments::Update(&vehicle,.1f,frame);
 expected=RoadInstrumentPolicy::Read(-140,3000,1);
 assert(speed.m_transformLocal.rotate.x==-expected.angle[0]);
 assert(fuel.m_transformLocal.rotate.x==-expected.angle[2]);
 RoadInstruments::Reset();
 assert((speed.m_flags&1)&&(rpm.m_flags&1)&&(fuel.m_flags&1));
 RoadInstruments::Update(&vehicle,0,frame);
 assert(!(speed.m_flags&1));
 frame.rpm=NAN;RoadInstruments::Update(&vehicle,.1f,frame);
 assert((rpm.m_flags&1)&&!(speed.m_flags&1)&&!(fuel.m_flags&1));
 vehicle.root=nullptr;RoadInstruments::Update(&vehicle,.1f,frame);
 vehicle.root=&desoto;frame.rpm=900;
 RoadInstruments::Update(&vehicle,0,frame);
 assert(!(oldSpeed.m_flags&1)&&!(oldRpm.m_flags&1)&&!(oldFuel.m_flags&1));
 RoadInstruments::Reset();
 assert(oldSpeed.m_flags&1);
 vehicle.root=&plain;RoadInstruments::Update(&vehicle,0,frame);previous=searches;
 for(int i=0;i<100;++i)RoadInstruments::Update(&vehicle,.1f,frame);
 assert(searches==previous);
 vehicle.root=&corvega;RoadInstruments::Update(&vehicle,0,frame);
 live=nullptr;RoadInstruments::Reset();
 assert(RoadInstruments::state.vehicleID==0);
 live=&vehicle;RoadInstruments::Update(&vehicle,0,frame);RoadInstruments::Update(nullptr,0,frame);
 assert(speed.m_flags&1);
 vehicle.root=&corvega;RoadInstruments::Update(&vehicle,0,frame);
 TESObjectREFR other{2,&desoto};frame.vehicleID=2;
 RoadInstruments::Update(&other,0,frame);
 assert((speed.m_flags&1)&&!(oldSpeed.m_flags&1));
 RoadInstruments::Reset();
 for(const auto& rig:RoadInstrumentPolicy::kRigs){
  NiAVObject root,nodes[RoadInstrumentPolicy::kMaxDials];
  unsigned count=0;
  for(unsigned i=0;i<RoadInstrumentPolicy::kMaxDials;++i){
   if(!rig.dials[i].node)continue;
   root.children[rig.dials[i].node]=&nodes[i];++count;
  }
  vehicle.root=&root;live=&vehicle;frame.vehicleID=1;frame.speed=-3500;frame.rpm=4200;frame.throttle=.4f;config.fuelOn=1;
  RoadInstruments::Update(&vehicle,0,frame);
  assert(RoadInstruments::state.rig==&rig);
  const auto sampled=RoadInstrumentPolicy::Read(rig,frame.speed,frame.rpm,.25f,.75f,.4f);
  for(unsigned i=0;i<RoadInstrumentPolicy::kMaxDials;++i){
   if(!rig.dials[i].node)continue;
   assert(!(nodes[i].m_flags&1));assert(nodes[i].m_transformLocal.rotate.x==-sampled.angle[i]);
  }
  previous=searches;RoadInstruments::Update(&vehicle,.001f,frame);assert(searches==previous);
  RoadInstruments::Update(&vehicle,.1f,frame);assert(searches==previous+count);
  RoadInstruments::Reset();
  for(auto& n:nodes)assert(n.m_flags&1);
 }
}
'''
cpp = WORK/'runtime.cpp'
cpp.write_text(prefix+source+checks)
for name, flags in [('optimised', ['-O2']), ('sanitised', ['-O1', '-g', '-fsanitize=address,undefined', '-no-pie'])]:
    exe = WORK/name
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags, '-I'+str(ROOT), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
    print(name+': telemetry, rate limit, idle suppression, hide/reset, missing roots, all rigs and invalid values passed')
