"""Run the production final camera pass against sphere-query and scene boundaries."""
import re
import csv
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'camera/DrivingCameraClearance.cpp').read_text()
source = re.sub(r'^#include .*\n', '', source, flags=re.M)
start = source.index('\tbool InitHooks()')
end = source.index('\n\tunsigned EngineSteps()', start)
source = source[:start] + source[end:]
source = re.sub(r'^\s*static CallDetour .*;\n', '', source, flags=re.M)
source = source.replace('*(const UInt8*)0x94A34E', 'collisionOpcode')
source = source.replace('offsetof(SpaceCollector, earlyOut) == 0x04', 'offsetof(SpaceCollector, earlyOut) == sizeof(void*)')
stubs = r'''
#include <cassert>
#include <cmath>
#include <cfloat>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <immintrin.h>
#include "camera/DrivingCameraClearance.h"
#include "camera/CameraObstructionPolicy.h"
#include "dynamics/HavokUnits.h"
#define __thiscall
#define __fastcall
using UInt8=uint8_t; using UInt32=uint32_t;
static unsigned caller=0x94B7D7; unsigned _ReturnAddress(){return caller;}
unsigned GetCurrentThreadId(){return 1;}
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3()=default; NiVector3(float a,float b,float c):x(a),y(b),z(c){}
 __m128 PS() const {return _mm_set_ps(0,z,y,x);}
 void SetPS(__m128 p){float a[4];_mm_storeu_ps(a,p);x=a[0];y=a[1];z=a[2];}
};
struct NiVector4 {float x=0,y=0,z=0,w=0;};
struct alignas(16) hkVector4 : NiVector4 {
 void SetPS(__m128 p){_mm_store_ps(&x,p);}
};
struct NiMatrix33 {
 float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};
 NiMatrix33()=default;explicit NiMatrix33(const NiMatrix33&)=default;
 void MultiplyMatrices(const NiMatrix33& b){NiMatrix33 a(*this);for(int r=0;r<3;++r)for(int c=0;c<3;++c){cr[r][c]=0;for(int k=0;k<3;++k)cr[r][c]+=a.cr[r][k]*b.cr[k][c];}}
 void Transpose(NiMatrix33& out) const {for(int r=0;r<3;++r)for(int c=0;c<3;++c)out.cr[r][c]=cr[c][r];}
 __m128 operator*(__m128 p) const {float a[4],b[4]={};_mm_storeu_ps(a,p);for(int r=0;r<3;++r)for(int c=0;c<3;++c)b[r]+=cr[r][c]*a[c];return _mm_loadu_ps(b);}
 void FromEulerPRY(__m128 p){float a[4];_mm_storeu_ps(a,p);*this={};
  NiMatrix33 rx,ry,rz;float s=std::sin(a[0]),c=std::cos(a[0]);rx.cr[1][1]=rx.cr[2][2]=c;rx.cr[1][2]=s;rx.cr[2][1]=-s;
  s=std::sin(a[1]);c=std::cos(a[1]);ry.cr[0][0]=ry.cr[2][2]=c;ry.cr[0][2]=-s;ry.cr[2][0]=s;
  s=std::sin(a[2]);c=std::cos(a[2]);rz.cr[0][0]=rz.cr[1][1]=c;rz.cr[0][1]=s;rz.cr[1][0]=-s;
  *this=rx;MultiplyMatrices(ry);MultiplyMatrices(rz);
 }
};
struct NiTransform {
 NiMatrix33 rotate;NiVector3 translate;float scale=1;
 void GetInverse(NiTransform& out) const {rotate.Transpose(out.rotate);out.scale=1/scale;out.translate.SetPS((out.rotate*translate.PS())*_mm_set1_ps(-out.scale));}
};
class TESObjectREFR;
class NiAVObject {public:NiAVObject* m_parent=nullptr;NiTransform m_transformLocal,m_transformWorld;TESObjectREFR* ref=nullptr;bool hidden=false;};
struct NiFrustum {struct {float l=-1,r=1,t=.5625f,b=-.5625f;} viewPort;float dNear=5;bool ortho=false;};
class NiCamera : public NiAVObject {public:NiFrustum frustum;};
class TESObjectREFR {public:unsigned refID=0;bool actor=false;bool IsActor()const{return actor;}};
template<class T>T CdeclCall(unsigned address,NiAVObject* node){assert(address==0x56F930);return node->ref;}
class hkpWorldObject;
struct hkpShape {unsigned vtbl=0x10CB5AC;};
struct hkpSphereShape : hkpShape {float radius=10/HavokUnits::kGameUnitsPerPosition;};
constexpr unsigned kVtbl_hkpSphereShape=0x10CB5AC;
struct hkCdBody {
 hkpShape* shape=nullptr;hkpWorldObject* object=nullptr;TESObjectREFR* ref=nullptr;
 const hkCdBody* GetRoot()const{return this;}
 hkpWorldObject* GetWorldObj()const{return object;}
 TESObjectREFR* GetParentRef()const{return ref;}
};
class hkpWorldObject {public:void* pWorld=(void*)1;hkCdBody cdBody;};
class hkpShapePhantom : public hkpWorldObject {public:struct {struct {hkVector4 translation;}transform;}motionState;};
class bhkSimpleShapePhantom {public:hkpWorldObject* refObject;};
struct hkCdPoint {NiVector4 point00,point10;hkCdBody* cdBody1=nullptr;hkCdBody* cdBody2=nullptr;};
struct hkpCdPoint {NiVector4 position,normal;const hkCdBody* bodyA=nullptr;const hkCdBody* bodyB=nullptr;};
struct hkEdge {hkVector4 point;float epsilon0,epsilon1;};
class PlayerCharacter {public:
 struct CameraCollision {bhkSimpleShapePhantom* phantom00=nullptr;};
 CameraCollision* cameaCollision=nullptr;unsigned refID=0x14;
 static PlayerCharacter* GetSingleton();
};
static PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
struct CallDetour {};
static unsigned frameNumber=1,ride=7;
static unsigned char collisionOpcode=0x74;
static float maxSetting[2]={},minSetting[2]={};
static uintptr_t kSetting_ChaseCameraMax=(uintptr_t)maxSetting,kSetting_VanityWheelMin=(uintptr_t)minSetting;
constexpr unsigned kAddr_MatrixFromEuler=0xA59540;
namespace Drivables {
 unsigned DrivablesFrame(){return frameNumber;}
 unsigned GetPlayerVehicle(){return ride;}
 namespace PlayerSeat {unsigned seatRide=0;unsigned Vehicle(){return seatRide;}bool Carries(unsigned ref){return ref&&ref==seatRide;}}
 namespace ChaseOrbit {
  bool Reshape(NiVector3&,const NiVector3&,NiVector3&,NiVector3&,bool&){return false;}
  void Aim(const NiVector3&,NiVector3&,bool=true){}
  bool RestoreResumeAnchor(unsigned,PlayerCharacter*,NiVector3&,NiVector3&,NiVector3&){return false;}
  void SampleFootAnchor(PlayerCharacter*,const NiVector3&){}
 }
 namespace DrivingCameraClearance {struct SpaceCollector;}
}
bool NativeCast(PlayerCharacter::CameraCollision*,NiVector3*,NiVector3*,hkCdPoint*);
void SpaceCast(bhkSimpleShapePhantom*,hkVector4*,hkEdge*,Drivables::DrivingCameraClearance::SpaceCollector*,Drivables::DrivingCameraClearance::SpaceCollector*);
template<class T> T ThisCall(unsigned a,PlayerCharacter::CameraCollision* c,NiVector3* s,NiVector3* e,hkCdPoint* p){assert(a==0x620BC0);return NativeCast(c,s,e,p);}
template<class T> T ThisCall(unsigned a,hkCdPoint* p){assert(a==0x621C40);*p={};}
template<class T> T ThisCall(unsigned a,NiMatrix33* m,float p,float r,float y){assert(a==kAddr_MatrixFromEuler);m->FromEulerPRY(_mm_set_ps(0,y,r,p));}
template<class T> T ThisCall(unsigned a,bhkSimpleShapePhantom* p,hkVector4* s,hkEdge* e,Drivables::DrivingCameraClearance::SpaceCollector* c,Drivables::DrivingCameraClearance::SpaceCollector* o){assert(a==0xC9EBA0);SpaceCast(p,s,e,c,o);}
'''
exercise = r'''
using namespace Drivables::DrivingCameraClearance;
static bool anchorBlocked=false,spaceBlocked=false,invalidCast=false,resetInNative=false,resetInSpace=false;
static TESObjectREFR pole{0xFF00214D};
static hkCdBody poleBody;
static TESObjectREFR pedestrian{0xFF00211D,true},ragdoll{0xFF002136,true};
static hkCdBody actorBody;
static unsigned actorCount=0;
static bool wallBehind=false,spaceActor=false,resetInReject=false,reenterReject=false;
static unsigned nodeOriginals=0;
static bool RejectOriginal(NiAVObject* node){
 ++nodeOriginals;
 if(resetInReject){Reset();node->ref=(TESObjectREFR*)1;}
 if(reenterReject){reenterReject=false;assert(!RejectNodeHook(node,nullptr));}
 return node->hidden;
}
bool NativeCast(PlayerCharacter::CameraCollision*,NiVector3*,NiVector3*,hkCdPoint* p){
 if(resetInNative){Reset();p->cdBody2=(hkCdBody*)1;return true;}
 if(invalidCast){p->point10.w=NAN;return true;}
 for(unsigned i=0;i<actorCount;++i){
  NiAVObject node;node.ref=i%2?&pedestrian:&ragdoll;
  if(!RejectNodeHook(&node,nullptr)){p->point10.w=.02f;p->cdBody2=&actorBody;return true;}
 }
 if(wallBehind){p->point10.w=.6f;p->cdBody2=&poleBody;return true;}
 p->point10.w=anchorBlocked?0:1;p->cdBody2=&poleBody;
 return anchorBlocked;
}
void SpaceCast(bhkSimpleShapePhantom* p,hkVector4* s,hkEdge* e,SpaceCollector* c,SpaceCollector* o){
 if(resetInSpace){Reset();return;}
 auto* obj=static_cast<hkpShapePhantom*>(p->refObject);obj->motionState.transform.translation=*s;
 assert(e->epsilon0==FLT_EPSILON&&e->epsilon1>0);
 if(spaceActor){hkpCdPoint pt{};pt.bodyA=&obj->cdBody;pt.bodyB=&actorBody;CollectSpace(o,nullptr,pt);CollectSpace(c,nullptr,pt);}
 if(spaceBlocked){hkpCdPoint pt{};pt.bodyA=&obj->cdBody;pt.bodyB=&poleBody;CollectSpace(o,nullptr,pt);CollectSpace(c,nullptr,pt);}
}
static unsigned lastInstant=0;
static void Original(PlayerCharacter*,NiVector3*,NiVector3*,unsigned instant){lastInstant=instant;}
static void SetupFrame(NiAVObject& camera,float native,float requested){
 ++frameNumber;s_anchor={0,0,0};s_anchorFrame=frameNumber;s_anchorPlayer=player.refID;s_anchorOwner=ride;s_anchorValid=true;
 s_requested={0,-requested,0};s_native={0,-native,0};s_mouseDirection={0,100,0};s_nativeLook={0,-native+100,0};s_orbit=true;
 camera.m_transformLocal.translate=s_native;camera.m_transformLocal.rotate={};
}
int main(){
 hkpSphereShape sphere;hkpShapePhantom body;body.cdBody.shape=&sphere;body.cdBody.object=&body;
 hkpWorldObject poleObject;poleBody.object=&poleObject;poleBody.ref=&pole;
 bhkSimpleShapePhantom phantom{&body};PlayerCharacter::CameraCollision collision{&phantom};player.cameaCollision=&collision;
 NiAVObject camera;NiCamera view;s_thread=1;s_original=Original;s_rejectNodeOriginal=RejectOriginal;s_sweepOriginal=NativeCast;
 actorBody.ref=&pedestrian;
 hkpWorldObject actorObject;actorBody.object=&actorObject;
 NiAVObject actorNode,wallNode;actorNode.ref=&pedestrian;wallNode.ref=&pole;
 assert(!RejectNodeHook(&actorNode,nullptr));
 {
  ActorQuery scope;
  assert(RejectNodeHook(&actorNode,nullptr));
  actorNode.ref=&ragdoll;assert(RejectNodeHook(&actorNode,nullptr));
  assert(!RejectNodeHook(&wallNode,nullptr));wallNode.hidden=true;assert(RejectNodeHook(&wallNode,nullptr));wallNode.hidden=false;
  reenterReject=true;assert(RejectNodeHook(&actorNode,nullptr)&&!s_rejectBusy);
  resetInReject=true;assert(!RejectNodeHook(&actorNode,nullptr)&&!s_rejectBusy);resetInReject=false;actorNode.ref=&pedestrian;
  assert(!ActorQueryActive());
 }
 assert(!ActorQueryActive());
 actorCount=100;NiVector3 start{0,0,0},end{0,500,0};hkCdPoint contact;
 unsigned skipped=ActorSkips();assert(!NativeSweepHook(&collision,nullptr,&start,&end,&contact));assert(ActorSkips()==skipped+100);
 wallBehind=true;assert(NativeSweepHook(&collision,nullptr,&start,&end,&contact)&&contact.cdBody2==&poleBody);
 float fraction=0;bool hit=false;assert(NativeSweep(&collision,start,end,fraction,hit)&&hit&&std::fabs(fraction-.6f)<.001f);
 ride=0;assert(NativeSweepHook(&collision,nullptr,&start,&end,&contact)&&contact.cdBody2==&actorBody);ride=7;
 ride=0;HorseExit(ragdoll.refID);
 caller=0;NativeCollisionHook(&player,nullptr,&end,&start,0);assert(lastInstant==1);
 NativeCollisionHook(&player,nullptr,&end,&start,0);assert(lastInstant==0);caller=0x94B7D7;
 for(unsigned i=0;i<12;++i){
  ++frameNumber;ActorQuery scope;
  actorNode.ref=&ragdoll;assert(RejectNodeHook(&actorNode,nullptr));
  actorNode.ref=&pedestrian;assert(!RejectNodeHook(&actorNode,nullptr));
  assert(!RejectNodeHook(&wallNode,nullptr));
 }
 spaceActor=true;actorBody.ref=&ragdoll;
 assert(HorseExitPath(&player,ragdoll.refID,start,end,start));
 actorBody.ref=&pedestrian;assert(!HorseExitPath(&player,ragdoll.refID,start,end,start));
 spaceActor=false;spaceBlocked=true;assert(!HorseExitPath(&player,ragdoll.refID,start,end,start));spaceBlocked=false;
 frameNumber+=3;{ActorQuery scope;actorNode.ref=&ragdoll;assert(!RejectNodeHook(&actorNode,nullptr));}
 HorseExit(0);ride=7;actorCount=0;wallBehind=false;
 SetupFrame(camera,596,596);Apply(&player,&camera,&view,ride,frameNumber,1.0f/75);
 assert(s_sample.status==Clear&&std::fabs(camera.m_transformLocal.translate.y+596)<.01f);
 spaceActor=true;assert(HandoffPath(&player,start,end));spaceBlocked=true;assert(!HandoffPath(&player,start,end));spaceBlocked=false;spaceActor=false;
 anchorBlocked=true;
 for(unsigned i=0;i<100;++i){
  SetupFrame(camera,5,596);Apply(&player,&camera,&view,ride,frameNumber,1.0f/75);
  assert(s_sample.status==Fallback&&s_sample.hitRef==pole.refID);
  assert(std::fabs(camera.m_transformLocal.translate.y+596)<.01f);
  assert(std::fabs(body.motionState.transform.translation.y)<.001f);
 }
 anchorBlocked=false;SetupFrame(camera,413,596);Apply(&player,&camera,&view,ride,frameNumber,1.0f/75);
 assert(std::fabs(camera.m_transformLocal.translate.y+596)<.01f);
 anchorBlocked=true;spaceBlocked=true;
 SetupFrame(camera,5,596);Apply(&player,&camera,&view,ride,frameNumber,1.0f/75);
 assert(s_sample.status==StartBlocked&&s_state.distance<5.01f&&!s_pose.valid);
 anchorBlocked=false;spaceBlocked=false;
 SetupFrame(camera,413,596);Apply(&player,&camera,&view,ride,frameNumber,1.0f/75);
 assert(s_sample.published<5.01f);
 for(unsigned i=0;i<12;++i){SetupFrame(camera,596,596);Apply(&player,&camera,&view,ride,frameNumber,1.0f/75);}
 assert(s_sample.published>5&&s_sample.published<10);
 invalidCast=true;SetupFrame(camera,20,596);Apply(&player,&camera,&view,ride,frameNumber,1.0f/75);
 assert(s_sample.status==InvalidQuery&&s_state.distance==20&&!s_pose.valid&&!s_busy);
 invalidCast=false;
 collisionOpcode=0xEB;SetupFrame(camera,596,596);Apply(&player,&camera,&view,ride,frameNumber,1.0f/75);
 assert(s_sample.status==ExternalCollisionPolicy&&!s_pose.valid&&!s_aim.valid);
 collisionOpcode=0x74;
 Reset();assert(!s_anchorValid&&!s_pose.valid&&!s_aim.valid&&!s_ignoreCount);
 //a local camera under a rotated, scaled parent publishes the same world-space clearance
 NiAVObject parent;parent.m_transformWorld.scale=2;parent.m_transformWorld.translate={100,200,300};
 parent.m_transformWorld.rotate.FromEulerPRY(_mm_set_ps(0,.8f,0,0));camera.m_parent=&parent;
 SetupFrame(camera,596,596);NiTransform inverse;parent.m_transformWorld.GetInverse(inverse);
 camera.m_transformLocal.translate.SetPS((inverse.rotate*s_native.PS())*_mm_set1_ps(inverse.scale)+inverse.translate.PS());
 Apply(&player,&camera,&view,ride,frameNumber,1.0f/75);
 NiVector3 world;world.SetPS((parent.m_transformWorld.rotate*camera.m_transformLocal.translate.PS())*_mm_set1_ps(2)+parent.m_transformWorld.translate.PS());
 assert(std::fabs(world.y+596)<.02f&&std::fabs(world.x)<.02f);
 camera.m_parent=nullptr;
 resetInNative=true;SetupFrame(camera,596,596);Apply(&player,&camera,&view,ride,frameNumber,1.0f/75);
 assert(!s_anchorValid&&!s_pose.valid&&!s_state.valid&&!s_busy);resetInNative=false;
 resetInSpace=true;anchorBlocked=true;SetupFrame(camera,5,596);Apply(&player,&camera,&view,ride,frameNumber,1.0f/75);
 assert(!s_anchorValid&&!s_pose.valid&&!s_state.valid&&!s_busy);resetInSpace=false;anchorBlocked=false;
 Reset();SetupFrame(camera,596,596);Apply(&player,&camera,&view,ride,frameNumber,1.0f/75);
 struct Sample {float dt,distance;bool blocked;};
 const Sample recorded[] = {RECORDED_SAMPLES};
 for(const auto& row:recorded){
  anchorBlocked=row.blocked;SetupFrame(camera,row.distance,596);Apply(&player,&camera,&view,ride,frameNumber,row.dt);
  if(row.blocked) assert(s_sample.status==Fallback&&s_sample.published>100);
  assert(std::isfinite(s_sample.published)&&!s_busy);
 }
 puts("PASS production camera pass: native collapse, safe fallback, trapped pivot, actual-distance recovery, invalid query, reset, interop and parent transform");
}
'''
with (ROOT / 'tests/data/TankCameraObstruction.csv').open() as stream:
    recorded = list(csv.DictReader(stream))
assert len(recorded) > 190 and any(row['status'] == '8' for row in recorded)
exercise = exercise.replace('RECORDED_SAMPLES', ','.join(
    '{' + row['dt'] + 'f,' + row['native_distance'] + 'f,' + ('true' if row['status'] == '8' else 'false') + '}'
    for row in recorded))
with tempfile.TemporaryDirectory(prefix='camera-runtime-') as directory:
    cpp = Path(directory) / 'camera.cpp'
    cpp.write_text(stubs + source + exercise)
    for name, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-pie', '-no-pie'])]:
        exe = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', *flags, '-Wall', '-Wextra', '-Werror',
                        '-Wno-unused-function', '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
