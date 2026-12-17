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
 struct {NiMatrix33 rotate;struct {float x=0;} translate;} m_transformLocal;
 std::map<std::string,NiAVObject*> children;
 NiAVObject* GetObjectByName(NiFixedString* name){++searches;auto i=children.find(name->name);return i==children.end()?nullptr:i->second;}
 void SetHidden(bool value){m_flags=value?m_flags|1:m_flags&~1;}
 void UpdateDownwardPass(const NiUpdateData& update,unsigned flags){assert(!update.updateControllers&&!flags);++transforms;}
};
struct TESForm {UInt32 refID;};
struct TESObjectREFR {UInt32 refID;NiAVObject* root;TESForm* baseForm=nullptr;NiAVObject* GetRefNiNode(){return root;}};
namespace Drivables {
static UInt32 profileForm=0,declaredForm=0;
static unsigned declaredCount=0;
static const RoadInstrumentPolicy::Dial* declaredGauges=nullptr;
namespace OneBody {static UInt32 ProfileFormForRef(TESObjectREFR*){return profileForm;}}
static unsigned catalogGeneration=1;
namespace VehicleAddonParts {static unsigned Generation(){return catalogGeneration;}static const RoadInstrumentPolicy::Dial* Gauges(unsigned form,unsigned& count){count=form&&form==declaredForm?declaredCount:0;return count?declaredGauges:nullptr;}}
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
 {
  NiAVObject addon,needle,bar,lever,decoy;
  addon.children={{"AddonSpeed",&needle},{"AddonFuel",&bar},{"AddonThrottle",&lever},{"CorvegaDialSpeed",&decoy}};
  RoadInstrumentPolicy::Dial dials[4];
  dials[0].node="AddonSpeed";dials[0].maximum=160;dials[0].start=-100;dials[0].sweep=200;dials[0].units=DashboardPolicy::kKmh;
  dials[1].node="AddonFuel";dials[1].reading=RoadInstrumentPolicy::kFuel;dials[1].maximum=1;dials[1].slide=true;dials[1].start=-2;dials[1].sweep=4;
  dials[2].node="AddonRpm";dials[2].reading=RoadInstrumentPolicy::kRpm;dials[2].maximum=6000;
  dials[3].node="AddonThrottle";dials[3].reading=RoadInstrumentPolicy::kThrottle;dials[3].maximum=.5f;dials[3].slide=true;dials[3].start=10;dials[3].sweep=-20;
  declaredGauges=dials;declaredCount=4;declaredForm=0x05000800;
  TESForm base{0x05000800},livery{0x05000900};
  TESObjectREFR car{7,&addon,&base};live=&car;frame.vehicleID=7;frame.speed=700;frame.rpm=2000;config.fuelOn=1;
  const auto logged=logs;
  RoadInstruments::Update(&car,0,frame);
  assert(RoadInstruments::state.rig==&RoadInstruments::state.declared&&RoadInstruments::state.mask==11&&logs==logged+1);
  assert(!(needle.m_flags&1)&&!(bar.m_flags&1)&&(decoy.m_flags&1));
  const float kmh=DashboardPolicy::DisplaySpeed(700,DashboardPolicy::kKmh);
  assert(needle.m_transformLocal.rotate.x==-RoadInstrumentPolicy::Angle(kmh/160,-100,200));
  assert(bar.m_transformLocal.translate.x==-1&&bar.m_transformLocal.rotate.x==0&&lever.m_transformLocal.translate.x==10);
  config.fuelOn=0;RoadInstruments::Update(&car,.1f,frame);
  assert(bar.m_transformLocal.translate.x==2);
  frame.throttle=-3;RoadInstruments::Update(&car,.1f,frame);
  assert(lever.m_transformLocal.translate.x==10);
  frame.throttle=.25f;RoadInstruments::Update(&car,.1f,frame);
  assert(lever.m_transformLocal.translate.x==0);
  frame.throttle=9;RoadInstruments::Update(&car,.1f,frame);
  assert(lever.m_transformLocal.translate.x==-10);
  auto moved=transforms;RoadInstruments::Update(&car,.1f,frame);assert(transforms==moved);
  RoadInstruments::Reset();
  assert((needle.m_flags&1)&&(bar.m_flags&1)&&(lever.m_flags&1)&&bar.m_transformLocal.translate.x==2);
  RoadInstruments::Update(&car,0,frame);
  assert(!(bar.m_flags&1)&&!(lever.m_flags&1)&&transforms==moved+3);
  RoadInstruments::Reset();
  TESObjectREFR hull{8,&addon,&livery};profileForm=0x05000800;live=&hull;frame.vehicleID=8;
  RoadInstruments::Update(&hull,0,frame);
  assert(RoadInstruments::state.rig==&RoadInstruments::state.declared&&!(bar.m_flags&1));
  ++catalogGeneration;dials[1].node=nullptr;
  RoadInstruments::Reset();
  assert(!(bar.m_flags&1)&&!RoadInstruments::state.rig);
  dials[1].node="AddonFuel";RoadInstruments::Update(&hull,0,frame);
  assert(RoadInstruments::state.rig==&RoadInstruments::state.declared&&RoadInstruments::state.generation==catalogGeneration);
  ++catalogGeneration;dials[1].node=nullptr;
  const auto stale=searches;RoadInstruments::Update(&hull,0,frame);
  assert(RoadInstruments::state.generation==catalogGeneration&&searches>stale);
  dials[1].node="AddonFuel";
  RoadInstruments::Reset();
  profileForm=0;RoadInstruments::Update(&hull,0,frame);
  assert(RoadInstruments::state.rig&&RoadInstruments::state.rig!=&RoadInstruments::state.declared);
  RoadInstruments::Reset();
  declaredGauges=nullptr;declaredCount=0;declaredForm=0;frame.throttle=0;
 }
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
    print(name+': telemetry, rate limit, idle suppression, hide/reset, missing roots, all rigs, declared gauges and invalid values passed')

def block(text, marker):
    start = text.index(marker)
    end = text.index('{', start)+1
    depth = 1
    while depth:
        depth += (text[end] == '{')-(text[end] == '}')
        end += 1
    return text[start:end]

pose = (ROOT/'drivables/WheelPose.cpp').read_text()
steer = block(pose, '\tvoid Steer(')
assert steer.index('TurnSteeringWheel(veh, root, state.steerVis);') < steer.index('if (config.nodeWheels)'), 'steering wheel turns for every visual steering path'
turn = block(pose, '\tstatic void TurnSteeringWheel(')
axis = block((ROOT/'drivables/VehicleNodes.cpp').read_text(), '\tvoid SetNodeAxisRot(')
axis = axis.replace('((uint8_t*(__cdecl*)(uint8_t*, const char*))kAddr_GetObjectByName)', 'FindNode')
wheel = r"""
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
using UInt8=unsigned char;using UInt32=unsigned;
struct TESForm {UInt32 refID;};
struct TESObjectREFR {TESForm* baseForm;};
namespace Drivables {
static float node[32];static unsigned updates=0;static UInt32 profileForm=0;
static UInt8* FindNode(UInt8*,const char* name){return std::strcmp(name,"AddonWheel")?nullptr:(UInt8*)node;}
static void UpdateSceneObject(UInt8* n){assert(n==(UInt8*)node);++updates;}
namespace OneBody {static UInt32 ProfileFormForRef(TESObjectREFR*){return profileForm;}}
namespace VehicleAddonParts {
struct SteeringWheelContract {const char* node;float lockDegrees;};
static SteeringWheelContract contract{"AddonWheel",90};
static const SteeringWheelContract* SteeringWheel(unsigned form){return form==0x05000800?&contract:nullptr;}
}
""" + axis + """
namespace WheelPose {
""" + turn + r"""
}
//0xA59540 x-only rows, from the engine's FromEulerAnglesXYZ
static void EngineX(float a,float* m){float c=cosf(a),s=sinf(a);float r[9]={1,0,0,0,c,s,0,-s,c};std::memcpy(m,r,sizeof(r));}
}
using namespace Drivables;
int main(){
 float* m=node+0x34/4;
 for(float a:{-2.5f,-.7f,0.f,.3f,1.9f}){
  float engine[9];EngineX(-a,engine);SetNodeAxisRot((uint8_t*)node,"AddonWheel",0,a);
  for(int i=0;i<9;++i)assert(fabsf(engine[i]-m[i])<1e-6f);
 }
 TESForm base{0x05000800},other{0x01000B03};TESObjectREFR car{&base};
 updates=0;WheelPose::TurnSteeringWheel(&car,(UInt8*)node,1);
 //right lock 90: local +y lands on +z, clockwise seen from -x, the driver's side when x points into the column
 assert(updates==1&&fabsf(m[1])<1e-6f&&fabsf(m[4])<1e-6f&&fabsf(m[7]-1)<1e-6f);
 WheelPose::TurnSteeringWheel(&car,(UInt8*)node,-.5f);
 assert(fabsf(m[4]-cosf(.7853982f))<1e-6f&&fabsf(m[7]+sinf(.7853982f))<1e-6f&&m[0]==1);
 TESObjectREFR builtin{&other};updates=0;WheelPose::TurnSteeringWheel(&builtin,(UInt8*)node,1);assert(!updates);
 profileForm=0x05000800;WheelPose::TurnSteeringWheel(&builtin,(UInt8*)node,1);assert(updates==1);
 profileForm=0;VehicleAddonParts::contract.node="Missing";updates=0;WheelPose::TurnSteeringWheel(&car,(UInt8*)node,1);assert(!updates);
 TESObjectREFR bare{nullptr};WheelPose::TurnSteeringWheel(&bare,(UInt8*)node,1);assert(!updates);
}
"""
wheel_cpp = WORK/'steering_wheel.cpp'
wheel_cpp.write_text(wheel)
exe = WORK/'steering_wheel'
subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g', '-fsanitize=address,undefined', str(wheel_cpp), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
print('steering wheel: engine x matrix parity, right-turn sense, livery profile, builtin and missing node passed')
