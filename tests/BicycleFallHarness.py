"""Run the production handoff against native transform and rigid-body contracts."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/BicycleFall.cpp').read_text()
source = source[source.index('namespace Drivables::BicycleFall'):]
hide = (root / 'camera/RiderFirstPerson.cpp').read_text()
hide = hide[hide.index('\tstatic FirstPersonBone* s_owners'):hide.index('\tbool EyePosition')]
physics = (root / 'drivables/HavokPhysics.cpp').read_text()
start = physics.index('\t\tif (!s_aiDriving && !s_cur->passiveMotion && s_cfg.bicycle && !s_cfg.motorcycle')
end, depth = physics.index('{', start) + 1, 1
while depth:
    depth += (physics[end] == '{') - (physics[end] == '}')
    end += 1
release = physics[start:end]
rest = physics[physics.index('\tconstexpr float kCycleRestSpeed'):physics.index('\tvoid UpdateHkRollover')]
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <cstdio>
#include <xmmintrin.h>
using UInt8 = unsigned char;
struct NiVector3 {
 float x=0,y=0,z=0;
 __m128 PS() const {return _mm_set_ps(0,z,y,x);}
 void SetPS(__m128 v){float a[4];_mm_storeu_ps(a,v);x=a[0];y=a[1];z=a[2];}
};
struct hkVector4 {float x=0,y=0,z=0,w=0;hkVector4()=default;
 hkVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){} };
struct NiMatrix33 {
 float cr[3][3]{{1,0,0},{0,1,0},{0,0,1}};
 __m128 operator*(__m128 v) const {float a[4];_mm_storeu_ps(a,v);float b[3]{};
  for(int i=0;i<3;++i)for(int j=0;j<3;++j)b[i]+=cr[i][j]*a[j];return _mm_set_ps(0,b[2],b[1],b[0]);}
 void MultiplyMatrices(const NiMatrix33& r){NiMatrix33 p;for(int i=0;i<3;++i)for(int j=0;j<3;++j){
  p.cr[i][j]=0;for(int k=0;k<3;++k)p.cr[i][j]+=cr[i][k]*r.cr[k][j];}*this=p;}
};
struct NiTransform {
 NiMatrix33 rotate;NiVector3 translate;float scale=1;
 //match the sdk's incomplete assignment so the test catches lost scales
 void operator=(const NiTransform& r){rotate=r.rotate;translate=r.translate;}
 void GetInverse(NiTransform& out){out.scale=1/scale;for(int i=0;i<3;++i)for(int j=0;j<3;++j)
  out.rotate.cr[i][j]=rotate.cr[j][i];out.translate.SetPS((out.rotate*translate.PS())*_mm_set_ps1(-out.scale));}
};
struct hkTransform {};
struct hkMotionState {hkTransform transform;struct {hkVector4 centerOfMass1;} sweptTransform;};
struct hkDiagonal {hkVector4 pt0,pt1;};
struct hkpShape {hkDiagonal bounds;unsigned reads=0;
 void GetSpaceDiagonal(hkTransform* t,float tolerance,hkDiagonal* out){assert(t && tolerance==0);*out=bounds;++reads;}};
struct hkpWorldObject {struct {hkpShape* shape=nullptr;} cdBody;};
struct hkpShapePhantom:hkpWorldObject {hkMotionState motionState;};
struct bhkCachingShapePhantom {hkpShapePhantom* refObject=nullptr;};
struct bhkCharacterController {bhkCachingShapePhantom* chrPhantom=nullptr;};
struct hkpMotion {
 hkMotionState motionState;
 hkVector4 linVelocity,angVelocity;unsigned writes=0;
 void SetLinearVelocity(hkVector4* v){linVelocity=*v;++writes;}
 void SetAngularVelocity(hkVector4* v){angVelocity=*v;++writes;}
};
struct hkpRigidBody:hkpWorldObject {hkpMotion motion;bool mobile=true;unsigned wakes=0;
 bool IsMobile(){return mobile;}void UpdateMotion(){++wakes;}};
struct bhkRigidBody {hkpRigidBody* refObject=nullptr;};
struct WorldObject {bhkRigidBody* wrapper=nullptr;bhkRigidBody* GetRigidBody(){return wrapper;}};
struct bhkNiCollisionObject {WorldObject* worldObj=nullptr;};
struct NiAVObject {
 NiAVObject* m_parent=nullptr;NiTransform m_transformLocal,m_transformWorld;
 bhkNiCollisionObject* m_collisionObject=nullptr;
 NiVector3& LocalTranslate(){return m_transformLocal.translate;}
 NiVector3& WorldTranslate(){return m_transformWorld.translate;}
 NiMatrix33& LocalRotate(){return m_transformLocal.rotate;}
};
struct NiFixedString {std::string name;static NiFixedString Intern(const char* s){return {s};}};
struct NiNode:NiAVObject {std::map<std::string,NiAVObject*> nodes;
 NiAVObject* GetObjectByName(NiFixedString* key){auto it=nodes.find(key->name);return it==nodes.end()?nullptr:it->second;}};
struct Actor {NiNode* root=nullptr;bool knocked=false,dead=false;NiNode* GetRefNiNode(){return root;}
 bool GetHasKnockedState(){return knocked;}bool GetDead(){return dead;}};
namespace Drivables {
void Log(const char*,...){}
void UpdateSceneObject(UInt8* raw){auto n=(NiAVObject*)raw;auto& p=n->m_parent->m_transformWorld;
 auto& l=n->m_transformLocal;auto& w=n->m_transformWorld;
 w.rotate=p.rotate;w.rotate.MultiplyMatrices(l.rotate);w.scale=p.scale*l.scale;
 w.translate.SetPS((p.rotate*l.translate.PS())*_mm_set_ps1(p.scale)+p.translate.PS());}
}
#include "drivables/BicycleFall.h"
#include "camera/RiderFirstPerson.h"
#include "dynamics/HavokBody.h"
void NiReplaceObject(NiAVObject** slot,NiAVObject* value){*slot=value;}
bool s_aiDriving=false,s_mountPhase=false,nearGround=true,s_impactBailoutPending=false,clearAir=false;
struct {bool bicycle=true,motorcycle=false,deckPropulsion=false;} s_cfg;
struct Bank {bool passiveMotion=false;struct {bool fWheelGnd[4]={};} springs;} bank;
Bank* s_cur=&bank;
struct {float upDot=.49f;} s_hkFrame;
struct HkBodyTouch {};
bool supportEnabled=false,supportEngaged=false,supportTouching=false,bodyTouch=false,turning=false;
namespace DeckSlopeRuntime { bool Turning(){return turning;} }
float supportUp=1;
namespace SupportRide {
 bool Enabled(){return supportEnabled;}
 bool Engaged(){return supportEngaged;}
 bool Touching(){return supportTouching;}
 float Up(float worldUp){return supportEngaged?supportUp:worldUp;}
}
bool HkRecentBodyTouch(float age,HkBodyTouch&){assert(age==.05f);return bodyTouch;}
HavokBody::PhysicalRolloverState s_hkRollover;
float linearSpeed=1,dt=1.0f/75;
using Drivables::Log;
'''
tests = r'''
int main(){
 ArmRelease();assert(s_impactBailoutPending);
 auto event=HavokBody::AdvancePhysicalRollover(s_hkRollover,.49f,1,1,true,false,1.0f/60,3);
 assert(event==HavokBody::kPhysicalRolloverNone && !s_hkRollover.active);
 for(bool* guard:{&s_aiDriving,&s_mountPhase,&bank.passiveMotion,&s_cfg.motorcycle,&s_cfg.deckPropulsion,&clearAir}){
  s_impactBailoutPending=false;*guard=true;ArmRelease();assert(!s_impactBailoutPending);*guard=false;
 }
 s_cfg.bicycle=false;ArmRelease();assert(!s_impactBailoutPending);s_cfg.bicycle=true;
 nearGround=false;ArmRelease();assert(!s_impactBailoutPending);nearGround=true;
 s_hkFrame.upDot=.5f;ArmRelease();assert(!s_impactBailoutPending);
 //a cycle that rides ramps: steep on the surface in its tyres' reach is riding, lying over on it is a fall,
 //tilted clear of everything is attitude
 supportEnabled=supportEngaged=supportTouching=true;bank.springs.fWheelGnd[2]=true;
 s_hkFrame.upDot=.1f;supportUp=.98f;ArmRelease();assert(!s_impactBailoutPending);
 supportUp=.49f;ArmRelease();assert(s_impactBailoutPending);s_impactBailoutPending=false;
 //coming back down a vertical face from an air, the tyres still short of it and the frame brushing it, as logged:
 //the face is in reach and the bike near enough square to it
 supportTouching=false;bodyTouch=true;supportUp=.63f;s_hkFrame.upDot=-.476f;linearSpeed=9;
 ArmRelease();assert(!s_impactBailoutPending);
 supportUp=.4f;ArmRelease();assert(s_impactBailoutPending);s_impactBailoutPending=false;bodyTouch=false;linearSpeed=1;
 //off the top of a ramp, past vertical and upside down in the air: nothing in reach and nothing touches it
 bank.springs.fWheelGnd[2]=false;supportEngaged=false;
 for(float up:{.1f,-.19f,-1.f}){s_hkFrame.upDot=up;ArmRelease();assert(!s_impactBailoutPending);}
 //thrown clear of every surface onto its side, the frame on the floor
 s_hkFrame.upDot=.48f;bodyTouch=true;ArmRelease();assert(s_impactBailoutPending);s_impactBailoutPending=false;bodyTouch=false;
 //on its side by a wall whose face a hanging tyre has in reach: the bike reads square to the wall while it slides
 supportEngaged=true;supportUp=.93f;s_hkFrame.upDot=.19f;bank.springs.fWheelGnd[1]=true;bodyTouch=true;
 ArmRelease();assert(!s_impactBailoutPending);
 //come to rest there it is down by the world, the slow top of an air and a turn round are not rest
 linearSpeed=.1f;
 for(int frame=0;frame<5;frame++){ArmRelease();assert(!s_impactBailoutPending);}
 linearSpeed=2;ArmRelease();assert(!s_impactBailoutPending && s_cycleRestTime==0);
 linearSpeed=.1f;turning=true;
 for(int frame=0;frame<40;frame++){ArmRelease();assert(!s_impactBailoutPending && s_cycleRestTime==0);}
 turning=false;
 for(int frame=0;frame<22;frame++){ArmRelease();assert(!s_impactBailoutPending);}
 ArmRelease();assert(s_impactBailoutPending && s_cycleRestTime==0);s_impactBailoutPending=false;
 s_hkFrame.upDot=.6f;for(int frame=0;frame<40;frame++){ArmRelease();assert(!s_impactBailoutPending);}
 linearSpeed=1;bodyTouch=false;bank.springs.fWheelGnd[1]=false;
 supportEnabled=supportEngaged=false;s_hkFrame.upDot=.1f;ArmRelease();assert(s_impactBailoutPending);s_impactBailoutPending=false;
 s_hkFrame.upDot=.5f;
 using namespace Drivables::BicycleFall;
 NiNode root,replacement;NiAVObject pivot,nonAccum,head;
 Actor actor;actor.root=&root;
 root.nodes["Bip01 NonAccum"]=&nonAccum;root.nodes["Bip01 Head"]=&head;
 nonAccum.m_parent=&pivot;head.m_parent=&nonAccum;
 hkpRigidBody bike,body;bhkRigidBody wrapper;wrapper.refObject=&body;
 WorldObject object;object.wrapper=&wrapper;bhkNiCollisionObject collision;collision.worldObj=&object;
 head.m_collisionObject=&collision;
 bike.motion.linVelocity={4,-2,1,0};bike.motion.angVelocity={0,0,2,0};
 bike.motion.motionState.sweptTransform.centerOfMass1={10,20,30,0};
 body.motion.motionState.sweptTransform.centerOfMass1={11,23,34,0};
 for(float scale:{.75f,1.0f,1.25f}){
  pivot.m_transformWorld.scale=scale;
  pivot.m_transformWorld.translate={100,200,300};
  pivot.m_transformWorld.rotate.cr[0][0]=0;pivot.m_transformWorld.rotate.cr[0][1]=-1;
  pivot.m_transformWorld.rotate.cr[1][0]=1;pivot.m_transformWorld.rotate.cr[1][1]=0;
  nonAccum.m_transformLocal.translate={3,8,22};nonAccum.m_transformLocal.scale=.9f;
  Drivables::UpdateSceneObject((UInt8*)&nonAccum);
  head.m_transformLocal.translate={1,2,3};head.m_transformLocal.scale=1.1f;
  Pose pose;
  assert(Capture(&actor,&root,&bike,pose));
  NiVector3 before=nonAccum.WorldTranslate();float worldScale=nonAccum.m_transformWorld.scale;
  NiMatrix33 beforeRotation=nonAccum.m_transformWorld.rotate;
  pivot.m_transformWorld.rotate=NiMatrix33();pivot.m_transformWorld.translate={-50,60,77};
  pivot.m_transformWorld.scale=1.3f;
  head.m_transformLocal.translate={0,0,0};head.m_transformLocal.scale=.1f;
  assert(Restore(&actor,pose));
  auto& after=nonAccum.WorldTranslate();
  assert(std::fabs(after.x-before.x)<.0001f && std::fabs(after.y-before.y)<.0001f && std::fabs(after.z-before.z)<.0001f);
  assert(std::fabs(nonAccum.m_transformWorld.scale-worldScale)<.0001f);
  for(int i=0;i<3;++i)for(int j=0;j<3;++j)assert(std::fabs(nonAccum.m_transformWorld.rotate.cr[i][j]-beforeRotation.cr[i][j])<.0001f);
  assert(head.m_transformLocal.scale==1.1f && head.LocalTranslate().z==3);
  assert(InheritMotion(&actor,pose)==0);actor.knocked=true;
  assert(InheritMotion(&actor,pose)==1);actor.knocked=false;
  actor.dead=true;assert(InheritMotion(&actor,pose)==1);actor.dead=false;
  assert(body.motion.linVelocity.x==-2 && body.motion.linVelocity.y==0 && body.motion.linVelocity.z==1);
  assert(body.motion.angVelocity.z==2);
  actor.knocked=true;body.mobile=false;assert(InheritMotion(&actor,pose)==0);body.mobile=true;
  body.motion.motionState.sweptTransform.centerOfMass1.x=NAN;
  assert(InheritMotion(&actor,pose)==0);body.motion.motionState.sweptTransform.centerOfMass1.x=11;
  actor.knocked=false;actor.root=&replacement;
  assert(!Restore(&actor,pose) && InheritMotion(&actor,pose)==0);
  actor.root=&root;pivot.m_transformWorld.scale=0;assert(!Restore(&actor,pose));
 }
 {
  //a head shrunk for the first-person view is captured at its own scale and comes back visible
  using namespace Drivables::RiderFirstPerson;
  FirstPersonBone owner;
  pivot.m_transformWorld.scale=1;head.m_transformLocal.scale=1.1f;
  SetFirstPersonBone(owner,&head,true);
  assert(head.m_transformLocal.scale==kFirstPersonHiddenScale && VisibleScale(&head)==1.1f);
  Pose hidden;assert(Capture(&actor,&root,&bike,hidden));
  SetFirstPersonBone(owner,nullptr,false);
  assert(head.m_transformLocal.scale==1.1f);
  assert(Restore(&actor,hidden) && head.m_transformLocal.scale==1.1f);
  head.m_transformLocal.scale=kFirstPersonHiddenScale;
  assert(VisibleScale(&head)==kFirstPersonHiddenScale);
  head.m_transformLocal.scale=1.1f;
 }
 Pose pose;assert(!Capture(nullptr,&root,&bike,pose));
 assert(!Capture(&actor,&replacement,&bike,pose));assert(!Capture(&actor,&root,nullptr,pose));
 bike.motion.linVelocity.x=NAN;assert(!Capture(&actor,&root,&bike,pose));
 assert(body.wakes==6 && body.motion.writes==12);
 hkpShape hullShape,headShape,capsuleShape;
 bike.cdBody.shape=&hullShape;body.cdBody.shape=&headShape;
 hullShape.bounds={{-1,-1,-1,0},{1,1,1,0}};
 headShape.bounds={{0,0,0,0},{2,2,2,0}};
 assert(!Separated(&actor,&bike,nullptr));
 headShape.bounds={{3,3,3,0},{4,4,4,0}};
 assert(Separated(&actor,&bike,nullptr));
 hkpShapePhantom phantom;phantom.cdBody.shape=&capsuleShape;
 bhkCachingShapePhantom phantomWrapper;phantomWrapper.refObject=&phantom;
 bhkCharacterController controller;controller.chrPhantom=&phantomWrapper;
 capsuleShape.bounds=hullShape.bounds;assert(!Separated(&actor,&bike,&controller));
 capsuleShape.bounds=headShape.bounds;assert(Separated(&actor,&bike,&controller));
 headShape.bounds.pt0.x=1;headShape.bounds.pt0.y=0;headShape.bounds.pt0.z=0;
 assert(!Separated(&actor,&bike,&controller));
 headShape.bounds.pt0.x=NAN;assert(!Separated(&actor,&bike,&controller));
 body.cdBody.shape=nullptr;assert(!Separated(&actor,&bike,&controller));
 assert(hullShape.reads>0 && capsuleShape.reads>0);
 assert(body.wakes==6 && body.motion.writes==12);
 puts("PASS bicycle fall pose, motion, lifetime guards and native body/capsule separation");
}
'''
with TemporaryDirectory() as temp:
    path = Path(temp) / 'fall.cpp'
    path.write_text(fixture + 'namespace Drivables::RiderFirstPerson {\n' + hide + '}\n' + source
                    + rest + '\nvoid ArmRelease(){\n' + release + '\n}\n' + tests)
    binary = Path(temp) / 'fall'
    subprocess.run(['g++', '-std=c++17', '-O2', '-I', str(root), str(path), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
