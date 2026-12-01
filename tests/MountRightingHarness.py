from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/VehicleRecovery.cpp').read_text()
start = source.index('\tconstexpr float kMountRightMaxSpeed')
end = source.index('\n\tMountRightResult PrepareVehicleForMount', start)
function = source[start:end].replace('bool unoccupied)', 'bool unoccupied = false)').replace(
    'bool unoccupied, float* standUp)', 'bool unoccupied = false, float* standUp = nullptr)')

fixture = r'''
#include "dynamics/HavokBody.h"
#include "dynamics/RecoveryPlacement.h"
#include "drivables/RecoveryPolicy.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <cstring>
#include <cfloat>
#include <xmmintrin.h>
using UInt32=unsigned; using UInt8=unsigned char;
struct NiVector3 { float x=0,y=0,z=0;
 __m128 PS() const {return _mm_set_ps(0,z,y,x);}
 void SetPS(__m128 v){alignas(16) float a[4];_mm_store_ps(a,v);x=a[0];y=a[1];z=a[2];}
};
struct NiMatrix33 { float cr[3][3]={};
 void MultiplyMatrices(const NiMatrix33& b){NiMatrix33 a=*this;
  for(int i=0;i<3;i++)for(int j=0;j<3;j++)
   cr[i][j]=a.cr[i][0]*b.cr[0][j]+a.cr[i][1]*b.cr[1][j]+a.cr[i][2]*b.cr[2][j];}
 __m128 operator*(__m128 v) const {alignas(16) float a[4];_mm_store_ps(a,v);
  return _mm_set_ps(0,cr[2][0]*a[0]+cr[2][1]*a[1]+cr[2][2]*a[2],
   cr[1][0]*a[0]+cr[1][1]*a[1]+cr[1][2]*a[2],
   cr[0][0]*a[0]+cr[0][1]*a[1]+cr[0][2]*a[2]);}
};
struct NiTransform {NiMatrix33 rotate;NiVector3 translate;float scale=1;
 void GetInverse(NiTransform& out) const {out.scale=1/scale;
  for(int i=0;i<3;i++)for(int j=0;j<3;j++)out.rotate.cr[i][j]=rotate.cr[j][i];
  NiVector3 neg{-translate.x,-translate.y,-translate.z};
  out.translate.SetPS((out.rotate*neg.PS())*_mm_set_ps1(out.scale));}
};
struct hkMatrix3x4 { float cr[3][4]={}; };
struct hkQuaternion { hkMatrix3x4 matrix; void operator=(const hkMatrix3x4& m){matrix=m;} };
struct hkVector4 { float x=0,y=0,z=0,w=0; hkVector4()=default;
 hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){} };
struct Motion {
 struct { struct { hkMatrix3x4 rotation; hkVector4 translation; } transform; } motionState;
 hkVector4 linVelocity,angVelocity;
 void SetLinearVelocity(hkVector4* v){linVelocity=*v;}
 void SetAngularVelocity(hkVector4* v){angVelocity=*v;}
};
struct hkpRigidBody { void* pWorld=(void*)1; Motion motion; } body, replacement;
struct NiAVObject {NiAVObject* m_parent=nullptr;NiTransform m_transformLocal,m_transformWorld;
 NiVector3& LocalTranslate(){return m_transformLocal.translate;}
 const NiMatrix33& WorldRotate() const {return m_transformWorld.rotate;}
} node;
struct Cell { UInt32 refID=3; } cell;
struct TESObjectREFR { UInt32 refID=1; Cell* parentCell=&cell; NiVector3 position,rotation;
 bool actor=false; bool IsActor(){return actor;} } vehicle, proxy;
using Actor=TESObjectREFR;
struct VehicleSessionState { bool passiveMotion=false; } session;
VehicleSessionState* s_cur=&session;
bool s_driving=true, safe=true, swapOnSet=false, switchOnTeleport=false;
bool s_hkPrevCmdValid=false,s_hkPrevVzValid=false,s_impactBailoutPending=false,s_balanceBailoutPending=false;
HavokBody::PhysicalRolloverState s_hkRollover;
UInt32 s_vehRefID=1,s_hkProxyID=2;
float s_heading=0,s_fAlpha=0;
constexpr float kGameUnitsPerHavok=7.0f, kHavokPerGameVel=0.0699219f;
unsigned queries=0,sets=0,sceneUpdates=0,resets=0;
hkpRigidBody* resolved=&body;
struct bhkRigidBody {
 void SetPositionAndRotation(hkVector4* p,hkQuaternion* q){
  ++sets;body.motion.motionState.transform.translation=*p;
  body.motion.motionState.transform.rotation=q->matrix;
  if(swapOnSet) resolved=&replacement;
 }
} wrapper;
enum MountRightResult { kMountRightFailed,kMountRightUnchanged,kMountRightApplied,kMountRightWaiting };
TESObjectREFR* RecoveryProxy(){return &proxy;}
TESObjectREFR* ResolveVehicleRef(){return &vehicle;}
UInt8* HkResolveBody(TESObjectREFR*,UInt8** w,NiAVObject** n){*w=(UInt8*)&wrapper;*n=&node;return (UInt8*)resolved;}
void Log(const char*,...){}
namespace FlightQuery {bool ReadShapeAabb(TESObjectREFR*,FlightShell::Vec3&,FlightShell::Vec3&){return false;}}
void ResetRightedMountPresentation(TESObjectREFR*){}
bool WalkRightTarget(TESObjectREFR*,const RecoveryPolicy::Pose&,const FlightShell::Vec3&,RecoveryPolicy::Pose&,hkMatrix3x4&){return false;}
float RestingBottom(float hullBottom){return hullBottom;}
bool riderValid=false;float riderYaw=0,rejectYaw=-100,clearanceYaw[2]={-100,-100};
bool SameYaw(float a,float b){return std::fabs(a-b)<0.0001f;}
bool MountRiderHeading(bool,float& heading){if(!riderValid)return false;heading=riderYaw;return true;}
bool ManualTarget(TESObjectREFR*,const RecoveryPolicy::Pose& at,RecoveryPolicy::Pose& target,
 unsigned& budget,hkMatrix3x4* rotation, FlightShell::Vec3* separate=nullptr,bool* clearance=nullptr){
 (void)separate;
 ++queries;assert(budget==1);if(!safe)return false;
 target=at;target.z+=12;bool fit=RecoveryPlacement::GroundRotation(at.yaw,0.1f,0.05f,rotation->cr);
 if(SameYaw(at.yaw,rejectYaw))return false;
 if(SameYaw(at.yaw,clearanceYaw[0])||SameYaw(at.yaw,clearanceYaw[1])){if(clearance)*clearance=true;return false;}
 return fit;
}
NiVector3 SceneWorldAngles(const NiMatrix33&){return {0.1f,0.05f,0.3f};}
void TeleportActor(Actor* a,const NiVector3& p){a->position=p;if(switchOnTeleport)s_driving=false;}
void SetAngleZ(Actor* a,float,float,float z){a->rotation.z=z;}
void ResetWalkerChannels(Actor*){}
UInt8* GetCharCtrl(Actor*){return nullptr;}
void ResetFallTime(Actor*,UInt8*){}
void UpdateSceneObject(UInt8*){++sceneUpdates;node.m_transformWorld=node.m_transformLocal;
 for(int i=0;i<3;i++)for(int j=0;j<3;j++)
  body.motion.motionState.transform.rotation.cr[i][j]=node.m_transformWorld.rotate.cr[j][i];}
void ResetDriveCommonState(TESObjectREFR*){++resets;}
void ResetDriveVelocity(){}
void SeedDriveTracking(const NiVector3&){}
void Reset(){
 body={};replacement={};vehicle={};proxy={};proxy.refID=2;session={};s_cur=&session;
 resolved=&body;safe=s_driving=true;swapOnSet=switchOnTeleport=false;
 queries=sets=sceneUpdates=resets=0;s_heading=s_fAlpha=0;node={};
 riderValid=false;riderYaw=0;rejectYaw=clearanceYaw[0]=clearanceYaw[1]=-100;
 auto& t=body.motion.motionState.transform;t.translation={100,200,300,0};
 t.rotation.cr[0][0]=1;t.rotation.cr[1][2]=1;t.rotation.cr[2][1]=-1;
 node.m_transformLocal.rotate.cr[0][0]=1;
 node.m_transformLocal.rotate.cr[1][2]=1;
 node.m_transformLocal.rotate.cr[2][1]=-1;
 node.m_transformWorld=node.m_transformLocal;
}
'''

checks = r'''
int main(){
 Reset();s_hkRollover.active=true;s_impactBailoutPending=true;s_hkPrevCmdValid=true;
 assert(RightVehicleForMount(&vehicle)==kMountRightApplied);
 assert(!s_hkRollover.active&&!s_impactBailoutPending&&!s_hkPrevCmdValid);
 assert(queries==1&&sets==1&&sceneUpdates==1&&resets==1);
 assert(vehicle.position.x==700&&vehicle.position.y==1400&&vehicle.position.z==2112);
 assert(std::fabs(s_heading-1.57079633f)<0.00001f);
 assert(body.motion.motionState.transform.rotation.cr[2][2]>.9f);
 assert(node.WorldRotate().cr[2][2]>.9f);
 assert(body.motion.linVelocity.x==0&&body.motion.angVelocity.x==0);
 puts("PASS righting uses the native body origin, preserves heading and commits the surveyed slope");
 Reset();safe=false;assert(RightVehicleForMount(&vehicle)==kMountRightFailed);
 assert(sets==0&&resets==0&&vehicle.position.z==0);
 puts("PASS failed ground or clearance proof cannot move a vehicle");
 Reset();body.motion.linVelocity.x=10;assert(RightVehicleForMount(&vehicle)==kMountRightFailed);
 assert(queries==0&&sets==0);
 Reset();body.motion.angVelocity.x=2;assert(RightVehicleForMount(&vehicle)==kMountRightFailed);
 assert(queries==0&&sets==0);
 puts("PASS moving or tumbling vehicles are not stopped to right them");
 Reset();auto& r=body.motion.motionState.transform.rotation;r={};r.cr[0][0]=r.cr[1][1]=r.cr[2][2]=1;
 assert(RightVehicleForMount(&vehicle)==kMountRightUnchanged&&queries==0&&sets==0);
 puts("PASS upright entry performs no ground survey or pose write");
 Reset();body.motion.motionState.transform.rotation.cr[0][0]=std::numeric_limits<float>::quiet_NaN();
 assert(RightVehicleForMount(&vehicle)==kMountRightFailed&&sets==0);
 Reset();session.passiveMotion=true;assert(RightVehicleForMount(&vehicle)==kMountRightFailed&&sets==0);
 puts("PASS corrupt orientation and unoccupied motion cannot enter righting");
 Reset();swapOnSet=true;body.motion.linVelocity.x=1;
 assert(RightVehicleForMount(&vehicle)==kMountRightFailed&&sets==1);
 assert(body.motion.linVelocity.x==1&&sceneUpdates==1&&resets==0);
 puts("PASS replacing the native body during the setter stops session mutation");
 Reset();vehicle.actor=true;switchOnTeleport=true;
 assert(RightVehicleForMount(&vehicle)==kMountRightFailed&&sets==0&&resets==0);
 puts("PASS ending the session during actor teleport prevents use of stale state");
 Reset();vehicle.actor=true;assert(RightVehicleForMount(&vehicle)==kMountRightApplied);
 assert(sets==1&&resets==1&&proxy.position.z==vehicle.position.z);
 puts("PASS actor and proxy receive the same validated destination");
 Reset();s_driving=false;session.passiveMotion=true;
 assert(RightVehicleForMount(&vehicle,true)==kMountRightApplied);
 assert(node.WorldRotate().cr[2][2]>.9f && sets==1 && !s_driving && session.passiveMotion);
 Reset();s_driving=false;
 assert(RightVehicleForMount(&vehicle,true)==kMountRightApplied && node.WorldRotate().cr[2][2]>.9f);
 puts("PASS unoccupied righting retains ownership and publishes the visible stance before entry");
 Reset();riderValid=true;riderYaw=0.3f;
 assert(RightVehicleForMount(&vehicle,true)==kMountRightApplied&&queries==1&&SameYaw(s_heading,0.3f));
 assert(body.motion.motionState.transform.rotation.cr[2][2]>.9f);
 puts("PASS a righted ride stands facing the way the player looks");
 Reset();riderValid=true;riderYaw=0.3f;rejectYaw=0.3f;
 assert(RightVehicleForMount(&vehicle,true)==kMountRightApplied&&queries==2&&SameYaw(s_heading,1.57079633f));
 puts("PASS a rider heading that does not fit falls back to the lying heading");
 Reset();riderValid=true;riderYaw=0.3f;clearanceYaw[0]=0.3f;
 assert(RightVehicleForMount(&vehicle,true)==kMountRightApplied&&queries==2&&SameYaw(s_heading,1.57079633f));
 puts("PASS a clear lying fit beats a rider heading the clearance cast refused");
 Reset();riderValid=true;riderYaw=0.3f;clearanceYaw[0]=0.3f;clearanceYaw[1]=1.57079633f;
 assert(RightVehicleForMount(&vehicle,true)==kMountRightApplied&&queries==2&&SameYaw(s_heading,0.3f));
 puts("PASS with no clear fit the ride stands up in place facing the rider");
}
'''

with TemporaryDirectory() as directory:
    path = Path(directory)
    cpp = path / 'mount.cpp'
    cpp.write_text(fixture + function + checks)
    for flags, name in [(['-O2', '-Wall', '-Wextra', '-Werror'], 'release'),
                        (['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'], 'sanitized')]:
        binary = path / name
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
