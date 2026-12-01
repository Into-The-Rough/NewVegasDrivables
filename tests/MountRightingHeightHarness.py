"""Run production placement with native shape queries and world collision stubbed."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/VehicleRecovery.cpp').read_text()
start = source.index('\t//the tyres rest at the onebody datum')
end = source.index('\n\tstatic void ResetRightedMountPresentation(', start)
fixture = r'''
#include "dynamics/RecoveryPlacement.h"
#include "drivables/RecoveryPolicy.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <limits>
using UInt8=unsigned char;
struct alignas(16) hkVector4 {
 float x=0,y=0,z=0,w=0;
 hkVector4()=default;
 hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){}
};
struct alignas(16) hkMatrix3x4 { float cr[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}}; };
struct hkTransform { hkMatrix3x4 rotation; hkVector4 translation; };
struct hkQuaternion { float x=1,y=0,z=0,w=0; };
struct hkDiagonal { hkVector4 pt0,pt1; };
constexpr float kGameUnitsPerHavok=7;
float oldMin=-68.7f, oldMax=-19.3f, newMin=19.3f, newMax=68.7f;
unsigned aabbCalls=0, casts=0;
struct Shape {
 void GetSpaceDiagonal(hkTransform* t,float tolerance,hkDiagonal* out) {
  assert(reinterpret_cast<std::uintptr_t>(t)%16==0);
  assert(reinterpret_cast<std::uintptr_t>(out)%16==0);
  assert(tolerance==0 && t->translation.x==0 && t->translation.y==0 && t->translation.z==0);
  bool before=(aabbCalls++ % 2)==0;
  assert(before ? t->rotation.cr[2][2]==-1 : t->rotation.cr[2][2]==1);
  out->pt0.z=(before?oldMin:newMin)/kGameUnitsPerHavok;
  out->pt1.z=(before?oldMax:newMax)/kGameUnitsPerHavok;
 }
} shape;
struct hkpRigidBody {
 struct { Shape* shape=nullptr; } cdBody;
 struct { struct { hkTransform transform; struct { hkQuaternion rotation1; } sweptTransform; } motionState; } motion;
} body;
struct bhkRigidBody {
 void GetPosition(hkVector4* p) { *p=body.motion.motionState.transform.translation; }
 void GetRotation(hkQuaternion* q) { *q=body.motion.motionState.sweptTransform.rotation1; }
} wrapper;
struct NiAVObject {} scene;
struct TESObjectREFR { unsigned refID=1; } vehicle;
struct PlayerCharacter { static PlayerCharacter* GetSingleton() { static PlayerCharacter p; return &p; } };
struct Config { unsigned oneBody=0,bicycle=0; float front=123.2f,rear=123.2f,halfTrack=98.245f; } s_cfg;
bool UsesTyreContact(const Config&){return true;}
float EffectiveDynamicsFrontDistance(const Config& c){return c.front;}
float EffectiveDynamicsRearDistance(const Config& c){return c.rear;}
float EffectiveDynamicsHalfTrack(const Config& c,float){return c.halfTrack;}
namespace OneBody { constexpr float kRestClearance=3; }
struct RecoveryTarget { float floor=4347,planeHeight=4347,roughness=0,pitch=0,roll=0; } surface;
struct Hit { unsigned serial=0,ownerRefID=0,ownerBaseID=0,layer=0,collisionType=0,motionType=0;
 FlightShell::Vec3 normal; int material=0; unsigned busy=0,budget=0,invalid=0; };
struct Trace { bool valid=false; Hit selectedHit; int stage=0,probe=0,sample=0;
 float expected[5]={},ground[5]={}; bool groundValid[5]={}; unsigned char source[5]={};
 struct {float pitch=0,roll=0,roughness=0;} expectedFit; };
struct RecoverySearchStats { Trace nearestReject; int lastStage=0;
 struct {float pitch=0,roll=0,roughness=0;} lastFit; };
const char* RecoveryFloorRejectReason(const RecoverySearchStats&,float,float){return "stub";}
constexpr float kRecoveryFallbackMaximumTilt=.24f,kRecoveryFallbackMaximumRoughness=18;
bool survey=true,bounds=true,clear=true;
FlightShell::CastResult collision;
TESObjectREFR* RecoveryProxy(){return &vehicle;}
UInt8* HkResolveBody(TESObjectREFR*,UInt8** w,NiAVObject** r) {
 *w=reinterpret_cast<UInt8*>(&wrapper); *r=&scene; return reinterpret_cast<UInt8*>(&body);
}
unsigned VehicleFilterInfo(TESObjectREFR*,unsigned){return 0;}
const char* RecoveryRejectStageName(int){return "stub";}
const char* RecoveryProbeRejectName(int){return "stub";}
template<class... T> void Log(const char*,T...){}
bool RecoverySurfaceAt(TESObjectREFR*,PlayerCharacter*,Config,float,float,float,unsigned,
 RecoveryTarget& out,RecoverySearchStats&,float,float,float,bool,bool,bool=false){out=surface;return survey;}
namespace FlightQuery {
 bool ReadShapeAabb(TESObjectREFR*,FlightShell::Vec3& lo,FlightShell::Vec3& hi){
  lo={-30,-30,newMin};hi={30,30,newMax};return bounds;
 }
}
bool RecoveryCast(TESObjectREFR*,const RecoveryPolicy::Pose&,const RecoveryPolicy::Pose&,
 bool,bool,FlightShell::CastResult& out,hkMatrix3x4*){++casts;out=collision;return clear;}
'''
checks = r'''
int main() {
 body.cdBody.shape=&shape;
 body.motion.motionState.transform.rotation.cr[1][1]=-1;
 body.motion.motionState.transform.rotation.cr[2][2]=-1;
 RecoveryPolicy::Pose source={53273.9f,147335,4416.2f,5.989f},target;
 body.motion.motionState.transform.translation={source.x/7,source.y/7,source.z/7,0};
 hkMatrix3x4 upright;
 auto run=[&](bool right=true) {
  unsigned budget=1; casts=aabbCalls=0;
  return ManualTarget(&vehicle,source,target,budget,right?&upright:nullptr);
 };
 assert(run() && casts==1 && aabbCalls==2);
 assert(std::fabs(target.z-4329.7f)<.001f && target.x==source.x && target.y==source.y);
 assert(std::fabs(target.z-source.z)>61.4f);
 surface.floor=surface.planeHeight=4147;
 assert(!run() && casts==0);
 surface.floor=surface.planeHeight=4547;
 assert(!run() && casts==0);
 surface.floor=surface.planeHeight=4347;
 collision.valid=collision.startOverlap=true; collision.startNormal.z=0;
 assert(!run() && casts==1);
 collision.startOverlap=false; collision.trafficVeto=true;
 assert(!run() && casts==1);
 collision={}; clear=false;
 assert(!run() && casts==1); clear=true;
 oldMin=std::numeric_limits<float>::quiet_NaN(); assert(!run() && casts==0); oldMin=-68.7f;
 body.cdBody.shape=nullptr; assert(!run() && casts==0); body.cdBody.shape=&shape;
 assert(!run(false) && casts==0 && aabbCalls==0);
 survey=false; assert(!run() && aabbCalls==0); survey=true;
 bounds=false; assert(!run() && aabbCalls==0); bounds=true;
 //raised onebody hull: tyres, not the chassis, meet the floor when righted from its roof
 s_cfg.oneBody=1; oldMin=-237; oldMax=-126; newMin=126; newMax=237;
 source.z=surface.floor+237+2; body.motion.motionState.transform.translation.z=source.z/7;
 assert(run() && casts==1);
 assert(std::fabs(target.z-(surface.floor+RecoveryPlacement::kClearance+OneBody::kRestClearance))<.001f);
 (void)&WalkRightTarget;
 puts("mount righting height: logged inverted hull accepted, raised onebody hull seats its tyres; other floors, obstacles, traffic, missing evidence and ordinary placement remain rejected");
}
'''
with TemporaryDirectory() as directory:
    cpp = Path(directory) / 'height.cpp'
    cpp.write_text(fixture + source[start:end] + checks)
    for flags, name in ((['-O2', '-Wall', '-Wextra', '-Werror'], 'release'),
                        (['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'], 'sanitized')):
        binary = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
