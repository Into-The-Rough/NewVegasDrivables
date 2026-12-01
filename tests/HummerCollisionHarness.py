"""Check native tyre probes and parked support against the production coordinators."""
from pathlib import Path
import subprocess
import tempfile
import ContactSamplingHarness as contacts

ROOT = Path(__file__).resolve().parents[1]
prefix = contacts.prefix
probe = contacts.block(prefix, 'bool ProbeGroundSelected(const Context&')
prefix = prefix.replace(probe, r'''
NiVector3 observed[28]; float axleHeight[28];
int road=0;
bool ProbeGroundSelected(const Context&, const GroundRequest& request, const GroundOutputs& out) {
 assert(query < 28 && request.policy && request.policy->axleSupport && !request.policy->visualWheelSupport);
 unsigned sample=query%7;
 observed[query] = request.position; axleHeight[query++] = request.policy->axleZ;
 *out.height = road==1 ? (sample==3 ? 5.f : -20.f) : road==2 && sample==1 ? 5.f : 0.f;
 if(out.material)*out.material=5;
 if(out.baseForm)*out.baseForm=nullptr;
 if(out.body)*out.body=reinterpret_cast<UInt8*>(std::uintptr_t(sample+1));
 if(out.trace){*out.trace={};out.trace->valid=road!=3;out.trace->ownerRefID=100+sample;out.trace->material=5;}
 return road!=3;
}
''')
source = prefix + '}\n' + contacts.strip((ROOT/'drivables/ContactSampling.cpp').read_text()) + r'''
#include <cfloat>
#include <map>
#include "drivables/OneBodyPolicy.h"
struct FakeMotion { enum { kMotionType_FixedRigid=5 }; unsigned type=5; };
using hkpMotion=FakeMotion;
struct hkpWorldObject { unsigned collisionType=1; };
struct hkpRigidBody : hkpWorldObject { FakeMotion motion; };
namespace DatumFixture {
using namespace Drivables;
struct Owner { unsigned refID=0; TESForm* baseForm=nullptr; NiVector3 position; bool actor=false; bool IsActor(){return actor;} };
using TESObjectREFR=Owner;
struct DatumRayTrace {
 float top=0,bottom=0,ground=0; unsigned casts=0,pierces=0,ownerRef=0,ownerBase=0;
 NiVector3 normal; UInt8* body=nullptr;
};
constexpr float kDatumProbeAbove=512;
UInt32 WalkerProbeFilter(){return 0;}
hkpRigidBody groundBody,carBody; Owner hull,car,actor; int scenario=0;float floorHeight=0;
bool ProbeRay(float,float,float top,float,float,float bottom,UInt32,float* fraction,
 UInt32* hitActor,Owner** owner,void*,UInt8** body,NiVector3* normal) {
 bool obstacle=scenario<5 && top>50;
 *fraction=(top-(obstacle?50:floorHeight))/(top-bottom); *normal={0,0,1}; *hitActor=0;
 *owner=obstacle?&car:nullptr;
 *body=reinterpret_cast<UInt8*>(obstacle?&carBody:&groundBody);
 if(obstacle && scenario==1)*owner=&hull;
 if(obstacle && scenario==2)*owner=&actor;
 if(obstacle && scenario==3)*hitActor=123;
 if(obstacle && scenario==4)*normal={1,0,0};
 return true;
}
DATUM
struct NiAVObject {
 struct {struct {float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};} rotate;float scale=1;NiVector3 translate;} m_transformWorld;
};
constexpr float kMaxDatumRecovery=320,kMaxDatumDrop=12,kMaxDatumLift=12,kTerrainBackedDatum=24,kDatumConsensusTolerance=12;
constexpr unsigned kAddr_SetLocationOnReference=1,kAddr_NiNodeSetLocalTranslate=2;
struct DatumSyncAudit {float targetZ=0;unsigned nextFrame=0;};
std::map<unsigned,DatumSyncAudit> s_datumSyncAudits;
bool DatumTerrainHeight(Owner*,float* z){*z=floorHeight;return true;}
void LogDatumSync(unsigned,Owner*,const char*,float){}
unsigned DrivablesFrame(){return 1;}
template<class T,class Object> T ThisCall(unsigned,Object* object,NiVector3* position) {
 if constexpr(std::is_same_v<Object,Owner>) object->position=*position;
 else object->m_transformWorld.translate=*position;
 if constexpr(!std::is_void_v<T>) return 1;
}
void UpdateSceneObject(UInt8*){}
FIT
void Check() {
 actor.actor=true;
 for(unsigned motion : {1u,4u,5u}) for(bool native : {false,true}) for(scenario=0;scenario<5;++scenario) {
  carBody.motion.type=motion;
  for(float axle : {40.f,69.38115f}) {
   float ground=-99;NiVector3 normal;DatumRayTrace trace;
   assert(SuspensionDatumRay(0,0,0,axle,&hull,nullptr,ground,normal,trace,native));
   float expected=scenario==0 && axle>50 && (native || motion==5)?50:0;
   assert(ground==expected && normal.z==1);
  }
 }
 Config c;c.nativeTyreCollision=true;c.wheelRadF=c.wheelRadR=69.38115f;
 c.wheelHalfWidthF=c.wheelHalfWidthR=38.8006f;c.restLenF=c.restLenR=60;
 c.dynamicsFrontDistance=c.dynamicsRearDistance=123.2f;
 c.suspensionHalfTrackF=93.59f;c.suspensionHalfTrackR=102.9f;c.hkPatchFraction=1;
 scenario=5;NiAVObject root;
 for(float floor : {0.f,50.f}) for(float gap : {-4.9f,.2f,1.4f,3.f,8.f}) {
  floorHeight=floor;hull.position=root.m_transformWorld.translate={0,0,floor+gap};
  auto result=ApplySuspensionParkedDatum(&hull,nullptr,&root,c,false);
  assert(result==OneBodyPolicy::kParkedDatumAccepted);
  assert(std::fabs(hull.position.z-floor)<.001f && std::fabs(root.m_transformWorld.translate.z-floor)<.001f);
 }
}
}
int main() {
 using namespace Drivables;
 Config c;c.nativeTyreCollision=true;c.hkPatchSamples=5;c.hkPatchFraction=1;
 c.wheelRadF=c.wheelRadR=69.38115f;c.restLenF=c.restLenR=60;
 c.wheelHalfWidthF=c.wheelHalfWidthR=38.8006f;
 c.dynamicsFrontDistance=c.dynamicsRearDistance=123.2f;
 c.suspensionHalfTrackF=93.59f;c.suspensionHalfTrackR=102.9f;
 TESObjectREFR vehicle;NiNode root;vehicle.root=&root;
 root.m_transformWorld.translate={17,29,31};vehicle.position={-900,-800,-700};
 for(float scale : {.8f,1.f,1.5f}) for(float pitch : {-.4f,0.f,.4f}) for(float roll : {-.2f,-.1f,0.f,.1f,.2f}) {
  root.m_transformWorld.scale=scale;root.m_transformWorld.rotate.pitch=pitch;root.m_transformWorld.rotate.roll=roll;
  ContactSampling::State state;SuspensionContactFrame frame;float previous[4]={},step=0;UInt32 misses=0;
  query=0;
  ContactSampling::Sample(state,&vehicle,nullptr,c,0,frame,{2.7f,500,600,previous,false},
   {step,misses},{CurrentSceneQueryContext,[](int){return 2.f;}});
  assert(query==28 && misses==0);
  for(int wheel=0;wheel<4;++wheel) {
   float x=(wheel<2?123.2f:-123.2f)*scale;
   float y=(wheel<2?93.59f:102.9f)*(wheel%2?-1:1)*scale,z=69.38115f*scale;
   float yr=y*std::cos(roll)-z*std::sin(roll),zr=y*std::sin(roll)+z*std::cos(roll);
   float axisX=-std::sin(roll)*std::sin(pitch),axisY=std::cos(roll),axisZ=std::sin(roll)*std::cos(pitch);
   float radial=std::sqrt(1-axisZ*axisZ);
   float offsetX=axisX*axisZ/radial*z,offsetY=axisY*axisZ/radial*z;
   auto observed=SceneQueries::observed[wheel*7];
   assert(std::fabs(observed.x-(17+x*std::cos(pitch)-zr*std::sin(pitch)+offsetX))<.001f);
   assert(std::fabs(observed.y-(29+yr+offsetY))<.001f);
   assert(std::fabs(SceneQueries::axleHeight[wheel*7]-(31+x*std::sin(pitch)+zr*std::cos(pitch)))<.001f);
   float depth=std::max(69.38115f*radial+(38.8006f-6)*std::fabs(axisZ),
       (69.38115f-3)*radial+38.8006f*std::fabs(axisZ))*scale;
   float expectedGap=(31+x*std::sin(pitch)+zr*std::cos(pitch)-depth)/scale;
   assert(std::fabs(frame.nativeTyreGap[wheel]-expectedGap)<.001f);
   assert(frame.body[wheel]);
  }
 }
 root.m_transformWorld.rotate={};root.m_transformWorld.scale=1;root.m_transformWorld.translate={};
 for(SceneQueries::road=1;SceneQueries::road<=3;++SceneQueries::road) {
  ContactSampling::State state;SuspensionContactFrame frame;float previous[4]={},step=0;UInt32 misses=0;
  query=0;
  ContactSampling::Sample(state,&vehicle,nullptr,c,0,frame,{0,0,0,previous,false},
   {step,misses},{CurrentSceneQueryContext,[](int){return 2.f;}});
  assert(query==28);
  for(int w=0;w<4;++w) {
   assert(frame.hit[w]==(SceneQueries::road!=3));
   if(SceneQueries::road==3) {assert(misses==4);continue;}
   int sample=SceneQueries::road==1?3:0;
   assert(frame.body[w]==reinterpret_cast<UInt8*>(std::uintptr_t(sample+1)));
   assert(frame.groundTrace[w].valid && frame.groundTrace[w].ownerRefID==100+sample);
   assert(std::fabs(frame.nativeTyreGap[w]-(sample==3?-2.f:0.f))<.001f);
  }
 }
 for(bool missing : {false,true}) {
  vehicle.root=missing?nullptr:&root;root.m_transformWorld.scale=0;
  ContactSampling::State state;SuspensionContactFrame frame;float previous[4]={},step=0;UInt32 misses=0;
  query=0;
  ContactSampling::Sample(state,&vehicle,nullptr,c,0,frame,{0,0,0,previous,false},
   {step,misses},{CurrentSceneQueryContext,[](int){return 2.f;}});
  assert(query==0 && misses==4);
  for(bool hit:frame.hit)assert(!hit);
 }
 DatumFixture::Check();
 puts("PASS native tyres: 45 body poses; narrow shoulder support, unreachable high edge, missing ground/root/scale; 60 support-filter cases; 10 parked corrections");
}
'''
source = source.replace('DATUM', contacts.block((ROOT/'drivables/OneBody.cpp').read_text(), 'static bool SuspensionDatumRay('))
source = source.replace('FIT', contacts.block((ROOT/'drivables/OneBody.cpp').read_text(), 'static OneBodyPolicy::ParkedDatumResult ApplySuspensionParkedDatum('))
with tempfile.TemporaryDirectory(prefix='hummer-collision-') as directory:
    cpp=Path(directory)/'collision.cpp';cpp.write_text(source)
    for mode,flags in [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
        exe=Path(directory)/mode
        subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
