"""Exercise the production adapter against IDA's matrix and scene contracts."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/HorseMount.cpp").read_text()


def block(name, text=source):
    start = text.index(name)
    end = text.index("{", start) + 1
    depth = 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <initializer_list>
#include "drivables/HorseSlope.h"
#include "drivables/HorseAction.h"
#define __thiscall
using UInt32=std::uintptr_t;
using UInt8=unsigned char;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiMatrix33 {
 float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};
 NiMatrix33()=default;
 explicit NiMatrix33(const NiMatrix33& m){std::memcpy(cr,m.cr,sizeof(cr));}
 NiMatrix33& operator=(const NiMatrix33& m){std::memcpy(cr,m.cr,sizeof(cr));return *this;}
};
struct NiTransform {NiMatrix33 rotate; NiVector3 translate;float scale=1;};
struct NiFixedString{const char* text;static NiFixedString Intern(const char* name){return {name};}};
struct NiAVObject {
 const char* name=""; NiAVObject* m_parent=nullptr; NiAVObject* child=nullptr;
 NiTransform m_transformLocal,m_transformWorld;
 NiAVObject* GetNiNode(){return this;}
 NiAVObject* GetObjectByName(NiFixedString* key){
  if(!std::strcmp(name,key->text))return this;return child?child->GetObjectByName(key):nullptr;
 }
};
using NiNode=NiAVObject;
struct TESForm {UInt32 refID=1;TESForm* worldSpace=nullptr;bool IsActor(){return true;}};
struct TESObjectREFR:TESForm {
 NiNode* root=nullptr;TESForm* parentCell=nullptr;NiVector3 position,rotation;
 NiNode* GetRefNiNode(){return root;}
};
using Actor=TESObjectREFR;
Actor horse;
Actor riderActor;
@declarations@
Signals GroundedSignals(){Signals signals={};signals.grounded=signals.controllerValid=true;return signals;}
struct Rider {
 float brakePose=0;
 HorseSlope::State slope;
 HorseSlope::Grounding ground;
 HorseSlope::Travel slopeTravel;
 UInt32 horseRefID=1,riderRefID=2,slopeRoot=0,slopeCell=0;
 bool player=true; unsigned slopeLogCount=0,groundLogCount=0,slopeLogReason=HorseSlope::kReleased;
 unsigned slopeLogGroup=~0u;
 float slopeRoll=0,slopeLogWait=0,slopeLogPitch=0,slopeLogHeight=0;
 bool active=true,suspended=false,deathActive=false,poseEverActive=true,hitActive=false;
 bool slopeWritten=false,slopeAttempted=false,slopeUnavailable=false;
 float mountHold=0,dismountHold=0;
 HorseAction::State action;
 const char* tag="test";
};
void Log(const char*,...){}
template<class Ret=void,class... Args> Ret ThisCall(UInt32 fn,Args... args){
 return reinterpret_cast<Ret(*)(Args...)>(fn)(args...);
}
template<class Ret,class... Args> Ret CdeclCall(UInt32 fn,Args... args){
 return reinterpret_cast<Ret(*)(Args...)>(fn)(args...);
}
//row-major multiply and clockwise Euler signs read directly from PC IDA.
NiVector3* Vector(const NiMatrix33* m,NiVector3* out,const NiVector3* v){
 *out={m->cr[0][0]*v->x+m->cr[0][1]*v->y+m->cr[0][2]*v->z,
 m->cr[1][0]*v->x+m->cr[1][1]*v->y+m->cr[1][2]*v->z,
 m->cr[2][0]*v->x+m->cr[2][1]*v->y+m->cr[2][2]*v->z};return out;
}
NiMatrix33* Product(const NiMatrix33* a,NiMatrix33* out,const NiMatrix33* b){
 NiMatrix33 m;
 for(int i=0;i<3;++i)for(int j=0;j<3;++j){
  m.cr[i][j]=0;for(int k=0;k<3;++k)m.cr[i][j]+=a->cr[i][k]*b->cr[k][j];
 }*out=m;return out;
}
void Yaw(NiMatrix33* m,float angle){
 *m=NiMatrix33();m->cr[0][0]=m->cr[1][1]=std::cos(angle);
 m->cr[0][1]=std::sin(angle);m->cr[1][0]=-std::sin(angle);
}
void Euler(NiMatrix33* m,float x,float y,float z){
 assert(y==0&&z==0);*m=NiMatrix33();
 m->cr[1][1]=m->cr[2][2]=std::cos(x);
 m->cr[1][2]=std::sin(x);m->cr[2][1]=-std::sin(x);
}
void Invert(NiTransform* m,NiTransform* out){
 for(int i=0;i<3;++i)for(int j=0;j<3;++j)out->rotate.cr[i][j]=m->rotate.cr[j][i];
 out->scale=1/m->scale;NiVector3 v{-m->translate.x,-m->translate.y,-m->translate.z};
 Vector(&out->rotate,&out->translate,&v);
 out->translate.x*=out->scale;out->translate.y*=out->scale;out->translate.z*=out->scale;
}
auto kVector=reinterpret_cast<UInt32>(&Vector);
auto kInvert=reinterpret_cast<UInt32>(&Invert);
NiAVObject* Find(NiNode* root,const char* name){
 if(!root)return nullptr;if(!std::strcmp(root->name,name))return root;
 return Find(root->child,name);
}
unsigned queries=0,splices=0,updates=0;
bool frontHit=true,rearHit=true,centreHit=true;
float groundDrop=0;
float grade=0.2f;
constexpr unsigned LAYER_CAMERAPICK=37;
namespace Drivables {
 struct Config{bool mountSurfaceJumpSounds=false;unsigned mountSlopeAlignment=1,horseAppearance=1,mountFallClips=1;};
 struct Bank{Config cfg;struct {unsigned livingMountSolo=255;} mountSolo;struct {float speed=216.8f;} planarMotion;} bank; Bank* s_cur=&bank;
#define s_livingMountSolo (s_cur->mountSolo.livingMountSolo)
#define s_cfg (s_cur->cfg)
 bool s_mountPhase=false,s_livingMountSwimming=false,s_livingMountJumping=false;
 float& s_speed=bank.planarMotion.speed;
 auto kAddr_MakeZRotation=reinterpret_cast<UInt32>(&Yaw);
 auto kAddr_MatrixMultiply=reinterpret_cast<UInt32>(&Product);
 auto kAddr_MatrixFromEuler=reinterpret_cast<UInt32>(&Euler);
 auto kAddr_GetObjectByName=reinterpret_cast<UInt32>(&Find);
 TESForm* LookupForm(UInt32 id){return id==horse.refID?&horse:id==2?&riderActor:nullptr;}
 NiVector3 WorldDeltaToLocal(NiAVObject* parent,const NiVector3& delta){
  NiTransform inverse;Invert(&parent->m_transformWorld,&inverse);
  NiVector3 v;Vector(&inverse.rotate,&v,&delta);
  return {v.x*inverse.scale,v.y*inverse.scale,v.z*inverse.scale};
 }
 void UpdateSceneObject(UInt8* raw){
  ++updates;auto node=reinterpret_cast<NiNode*>(raw);
  if(auto p=node->m_parent){
   Product(&p->m_transformWorld.rotate,&node->m_transformWorld.rotate,&node->m_transformLocal.rotate);
   NiVector3 v;Vector(&p->m_transformWorld.rotate,&v,&node->m_transformLocal.translate);
   node->m_transformWorld.translate={p->m_transformWorld.translate.x+v.x*p->m_transformWorld.scale,
    p->m_transformWorld.translate.y+v.y*p->m_transformWorld.scale,p->m_transformWorld.translate.z+v.z*p->m_transformWorld.scale};
   node->m_transformWorld.scale=p->m_transformWorld.scale*node->m_transformLocal.scale;
  }else node->m_transformWorld=node->m_transformLocal;
  if(node->child)UpdateSceneObject(reinterpret_cast<UInt8*>(node->child));
 }
 NiNode inserted;
 UInt8* SpliceNodeAbove(NiAVObject* bone,const char* own){
  assert(bone&&bone->m_parent);
  inserted=NiNode();inserted.name=own;inserted.m_parent=bone->m_parent;
  inserted.child=bone;bone->m_parent->child=&inserted;bone->m_parent=&inserted;++splices;
  return reinterpret_cast<UInt8*>(&inserted);
 }
 UInt32 VehicleFilterInfo(TESObjectREFR* ref,unsigned layer){assert(ref==&horse&&layer==37);return 37;}
 bool ProbeGround(float x,float y,float z,UInt32 filter,float* height,void*,void*,
  TESObjectREFR* ignore,TESObjectREFR* ignoreRider,void*,void*,NiVector3* normal){
  assert(filter==37&&ignore==&horse&&ignoreRider==&riderActor);++queries;
  float distance=(x-horse.position.x)*std::sin(horse.rotation.z)+(y-horse.position.y)*std::cos(horse.rotation.z);
  *height=z-groundDrop+distance*std::tan(grade);
  *normal={-std::sin(grade)*std::sin(horse.rotation.z),-std::sin(grade)*std::cos(horse.rotation.z),std::cos(grade)};
  return distance>0.01f?frontHit:distance<-0.01f?rearHit:centreHit;
 }
}
'''
production = "\n".join(block(name) for name in (
    "static NiVector3 SlopeVector(", "static NiMatrix33 SlopeProduct(",
    "static NiAVObject* SlopeNode(", "static void ForgetHorseSlope(", "static void ResetHorseSlope(", "static void BindHorseSlope(",
    "static NiMatrix33 Transposed(",
    "static HorseSlope::Reason SlopeContextReason(", "static HorseSlope::Solution SampleHorseGround(",
    "static bool UpdateGroundContactFor(",
    "static void TraceSlope(", "static void UpdateSlope(", "static bool ApplyHorseSlope(",
)).replace("0x4B4500", "kVector").replace("0x4B4880", "kInvert")
header = (root / "drivables/HorseMount.h").read_text()
fixture = fixture.replace("@declarations@", "\n".join((
    block("enum Action :") + ";",
    block("enum SoloClip :", header) + ";",
    block("struct Signals", header) + ";",
)))
main = (root / "Drivables.cpp").read_text()
start = main.index("\t\tbool nearGround = HorseMount::UpdateGroundContact(")
contact = main[start:main.index("\t\tif (!currentMount()", start)]
start = main.index("\t\tbool presentationAir =", start)
presentation = contact + main[start:main.index("\t\tMountAnimation::Frame animation =", start)]
production += r'''
#include "drivables/HorseFall.h"
namespace RideControls {enum class Action {Jump};static bool jumpHeld=false;bool Held(Action){return jumpHeld;}}
namespace HorseMount {
 Rider* presentationRider;
 bool UpdateGroundContact(bool grounded,bool airborne,bool jumping,float dt){
  return UpdateGroundContactFor(*presentationRider,grounded,airborne,jumping,dt);
 }
}
namespace Drivables {
 bool s_livingMountSoundAirborne=false,s_livingMountSawAirborne=false;
 float s_livingMountAirSeconds=0,s_livingMountLandTimer=0,s_hopperLaunchMS=0;
 unsigned landingSounds=0;
 void PlayVehicleSound(const char* path){assert(std::strstr(path,"landing.wav"));++landingSounds;}
 namespace hkpCharacterState {constexpr unsigned kState_Jumping=1;}
 unsigned Present(Rider& r,bool onGround,bool inAir,float dt,bool jumping=false,bool pairedJump=false,bool nativeJump=false,bool falling=false){
  HorseMount::presentationRider=&r;bool wasFalling=falling;
  struct Controller {struct {unsigned hkState=0;} chrContext;} native;
  native.chrContext.hkState=nativeJump?hkpCharacterState::kState_Jumping:0;
  Controller* controller=&native;
  s_livingMountJumping=jumping||pairedJump||nativeJump;
  HorseFall::Sample fallSample;fallSample.valid=true;fallSample.state=inAir?HorseFall::kInAir:HorseFall::kOnGround;
  LivingMount::JumpOutput jumpOutput{};jumpOutput.present=jumping||nativeJump||s_hopperLaunchMS>0;
  LivingMount::Output motion{};motion.animationGroup=LivingMount::kFastForwardGroup;
  float walkTop=122.5f;
  PRESENTATION
  return presentedGroup;
 }
}
'''.replace("PRESENTATION", presentation)

tests = r'''
bool Near(float a,float b){return std::fabs(a-b)<0.002f;}
void Equal(NiVector3 a,NiVector3 b){assert(Near(a.x,b.x)&&Near(a.y,b.y)&&Near(a.z,b.z));}
void Frame(Rider& r,const Signals& signals,float dt){
 UpdateGroundContactFor(r,signals.grounded,signals.airborne,signals.jumpTakeoff,dt);
 UpdateSlope(r,signals,dt);
}
void Terrain(){
 for(int hz:{30,60,75,144})for(float scale:{0.5f,1.0f,2.0f})for(float direction:{-1.0f,1.0f})for(float terrainGrade:{-.55f,0.f,.3f}){
  float dt=1.0f/hz;
  NiNode root,bone;root.name="Scene Root";bone.name="Bip01 NonAccum";
  root.child=&bone;bone.m_parent=&root;
  horse.root=&root;horse.rotation={};horse.parentCell=nullptr;
  root.m_transformLocal.scale=scale;
  Rider r;NiMatrix33 world,inverse;
  Signals grounded=GroundedSignals(),air=grounded;air.grounded=false;air.airborne=true;
  air.animationGroup=LivingMount::kFastForwardGroup;
  auto place=[&](){root.m_transformLocal.translate=horse.position;Drivables::UpdateSceneObject(reinterpret_cast<UInt8*>(&root));};
  auto settle=[&](){
   ResetHorseSlope(r);grade=terrainGrade*direction;Drivables::s_livingMountJumping=false;groundDrop=12*scale;horse.position={0,0,100};place();
   Drivables::s_speed=216.8f*direction;Drivables::s_hopperLaunchMS=0;
   Drivables::s_livingMountSoundAirborne=false;Drivables::landingSounds=0;
   Drivables::s_livingMountAirSeconds=Drivables::s_livingMountLandTimer=0;
   for(int f=0;f<hz*2;++f)Frame(r,grounded,dt);
   assert(r.ground.known&&Near(r.ground.clearance,12));
  };
  TESForm worldA,worldB,first,second;
  worldA.refID=10;worldB.refID=11;first.refID=21;second.refID=22;
  first.worldSpace=second.worldSpace=&worldA;
  horse.parentCell=&first;settle();
  assert(ApplyHorseSlope(r,&horse,&root,world,inverse));
  r.slopeRoll=direction*.20f;
  unsigned casts=queries;
  horse.position.x+=779.6f*dt;place();horse.parentCell=&second;
  Frame(r,grounded,dt);
  assert(queries==casts+3 && r.slopeCell==22 && r.slopeWritten);
  assert(std::fabs(r.slopeRoll)>.15f && r.slopeRoll*direction>0);
  assert(std::fabs(r.slope.height+12*scale)<.01f);
  assert(std::fabs(r.slope.pitch-grade)<.001f);
  //a short airborne crossing must recheck the surface before continuing support
  horse.parentCell=&first;horse.position.y-=760*dt;place();
  casts=queries;
  assert(UpdateGroundContactFor(r,false,true,false,dt));
  assert(queries==casts+3 && r.ground.assisted);
  UpdateSlope(r,air,dt);
  assert(std::fabs(r.slope.height+12*scale)<.01f);
  horse.parentCell=&second;frontHit=false;
  assert(!UpdateGroundContactFor(r,false,true,false,dt));
  assert(!r.ground.assisted && r.ground.blocked);
  UpdateSlope(r,air,dt);
  assert(r.slope.height<0 && r.slope.targetHeight==0);
  frontHit=true;
  for(int change=0;change<2;++change){
   first.worldSpace=&worldA;horse.parentCell=&first;settle();
   assert(ApplyHorseSlope(r,&horse,&root,world,inverse));
   r.slopeRoll=.2f;
   if(change==0)horse.position.x+=4096;
   else second.worldSpace=&worldB;
   horse.parentCell=&second;frontHit=false;
   Frame(r,grounded,dt);frontHit=true;
   assert(!r.slopeWritten && !r.slopeRoll && !r.slope.height && !r.slope.pitch);
  }
  horse.parentCell=nullptr;
  settle();
  float floor=horse.position.z-groundDrop;
  for(int episode=0;episode<3;++episode){
   unsigned before=queries;
   int frames=int(hz*0.4f);
   for(int f=0;f<frames;++f){
    float extra=8*std::sin(3.14159265f*(f+1)/frames);
    horse.position.y+=Drivables::s_speed*dt;
    floor+=Drivables::s_speed*dt*std::tan(grade);
    groundDrop=(12+extra)*scale;horse.position.z=floor+groundDrop;place();
    unsigned group=Drivables::Present(r,false,true,dt);
    assert(group==LivingMount::kFastForwardGroup&&r.ground.assisted);
    unsigned sampled=queries;float origin=horse.position.z;
    UpdateSlope(r,air,dt);
    assert(queries==sampled&&Near(r.slope.target,grade)&&r.slope.targetHeight<0);
    assert(ApplyHorseSlope(r,&horse,&root,world,inverse));assert(horse.position.z==origin);
   }
   assert(queries<=before+27);
   groundDrop=12*scale;horse.position.z=floor+groundDrop;place();
   Drivables::Present(r,true,false,dt);UpdateSlope(r,grounded,dt);
   assert(Drivables::landingSounds==0&&Drivables::s_livingMountLandTimer==0);
   for(int f=0;f<hz/5;++f)Frame(r,grounded,dt);
  }
  //a real jump cannot reacquire assistance near the floor later in its flight.
  for(int trigger=0;trigger<4;++trigger){
   settle();groundDrop=20*scale;horse.position.z+=8*scale;place();
   for(int f=0;f<int(hz*0.4f);++f){
    Drivables::s_hopperLaunchMS=trigger==3&&f==0?4.5f:0;
    Drivables::Present(r,false,true,dt,trigger==0&&f==0,trigger==1&&f==0,trigger==2&&f==0);
    assert(!r.ground.assisted);UpdateSlope(r,air,dt);
   }
   Drivables::Present(r,true,false,dt);assert(Drivables::landingSounds==1);
  }
  for(int failure=0;failure<4;++failure){
   settle();groundDrop=20*scale;horse.position.z+=8*scale;place();
   if(failure==0){frontHit=false;r.ground.age=HorseSlope::kNearGroundInterval;}
   if(failure==1){groundDrop=32*scale;horse.position.z+=12*scale;place();}
   if(failure==2)r.ground.groundedAge=0.2f;
   if(failure==3){horse.position.x+=100*scale;r.ground.age=0;place();}
   Drivables::Present(r,false,true,dt);assert(!r.ground.assisted&&r.ground.blocked);
   frontHit=true;horse.position.x=0;groundDrop=20*scale;place();
   unsigned before=queries;
   for(int f=0;f<hz/3;++f){
    Drivables::Present(r,false,true,dt);assert(!r.ground.assisted);UpdateSlope(r,air,dt);
   }
   assert(queries==before&&r.slope.target==0&&r.slope.targetHeight==0);
   assert(Drivables::Present(r,false,true,dt,false,false,false,true)==LivingMount::kJumpLoopGroup);
  }
  settle();groundDrop=20*scale;horse.position.z+=8*scale;place();
  for(int f=0;f<hz;++f){
   unsigned group=Drivables::Present(r,false,true,dt);
   if((f+1)*dt>HorseSlope::kNearGroundSeconds+dt){
    assert(!r.ground.assisted&&group==LivingMount::kFastForwardGroup);
   }
   UpdateSlope(r,air,dt);
  }
  //crest grace survives pressing Jump so takeoff fires immediately instead of buffering for landing
  settle();groundDrop=20*scale;horse.position.z+=8*scale;place();
  Drivables::s_livingMountAirSeconds=0.05f;
  RideControls::jumpHeld=true;
  {
   HorseMount::presentationRider=&r;
   HorseFall::Sample fallSample;fallSample.valid=true;fallSample.state=HorseFall::kInAir;
   bool onGround=false,inAir=true,falling=false;
   bool nearGround=HorseMount::UpdateGroundContact(onGround,inAir,
    falling||Drivables::s_livingMountJumping||Drivables::s_hopperLaunchMS>0
     ||(inAir&&!HorseFall::TerrainMotion(fallSample)),dt);
   bool jumpGrounded=onGround||(nearGround&&Drivables::s_livingMountAirSeconds<=0.12f);
   LivingMount::JumpState js{};
   auto jo=LivingMount::StepJump(js,true,jumpGrounded,inAir,dt,true);
   assert(nearGround&&jumpGrounded&&jo.request&&js.buffered==0);
  }
  RideControls::jumpHeld=false;
  //the animation call can move a reference after the early sample in the same cell.
  settle();groundDrop=20*scale;horse.position.z+=8*scale;place();
  Drivables::Present(r,false,true,dt);assert(r.ground.assisted);
  horse.position.x+=100*scale;place();UpdateSlope(r,air,dt);
  assert(r.slope.target==0&&r.slope.targetHeight==0&&r.ground.blocked);
  ResetHorseSlope(r);
 }
 std::puts("terrain contacts: repeated separations, fall selection, sounds, jumps, ledges, timeout and teleports passed");
}
int main(){
 for(float heading:{0.0f,0.7f,1.5707963f,3.1415926f,-1.5707963f}){
  for(float scale:{0.5f,1.0f,2.0f}){
   for(float tilt:{-0.8f,-0.25f,0.0f,0.25f,0.8f}){
    NiNode root,bip,bone,saddle;root.name="Scene Root";bip.name="Bip01";
    bone.name="Bip01 NonAccum";saddle.name="DrvHorseSaddle";
    root.child=&bip;bip.m_parent=&root;bip.child=&bone;bone.m_parent=&bip;bone.child=&saddle;saddle.m_parent=&bone;
    horse.root=&root;horse.position={1234,-2345,67};horse.rotation.z=heading;
    root.m_transformLocal.translate=horse.position;root.m_transformLocal.scale=scale;Yaw(&root.m_transformLocal.rotate,heading);
    bip.m_transformLocal.translate={2,3,1.5f};saddle.m_transformLocal.translate={0,36,111};
    Drivables::UpdateSceneObject(reinterpret_cast<UInt8*>(&root));
    NiVector3 original=saddle.m_transformWorld.translate;
    Rider r;r.slopeRoot=reinterpret_cast<UInt32>(&root);r.slope.pitch=tilt;r.slope.height=-40*scale;
    NiMatrix33 world,inverse;
    for(int frame=0;frame<120;++frame){
     assert(ApplyHorseSlope(r,&horse,&root,world,inverse));
     NiVector3 forward{std::sin(heading),std::cos(heading),0};
     NiVector3 actual=SlopeVector(world,forward);
     Equal(actual,{forward.x*std::cos(tilt),forward.y*std::cos(tilt),std::sin(tilt)});
     NiVector3 delta{original.x-horse.position.x,original.y-horse.position.y,original.z-horse.position.z};
     NiVector3 expected=SlopeVector(world,delta);
     expected={horse.position.x+expected.x,horse.position.y+expected.y,horse.position.z+expected.z+r.slope.height};
     Equal(saddle.m_transformWorld.translate,expected);
     Equal(SlopeVector(inverse,SlopeVector(world,delta)),delta);
     //the same tilt preserves the rider's trim, including the vertical seat offset.
     NiMatrix33 yaw;Yaw(&yaw,heading+0.15f);NiVector3 trim{1,2,-7.371f};
     Equal(SlopeVector(SlopeProduct(world,yaw),trim),SlopeVector(world,SlopeVector(yaw,trim)));
    }
    if (tilt==0) {
     r.brakePose=1; r.slope.height=0;
     assert(ApplyHorseSlope(r,&horse,&root,world,inverse));
     NiVector3 fore=SlopeVector(world,{std::sin(heading),std::cos(heading),0});
     assert(std::fabs(fore.z-std::sin(.08726646f))<.00001f && r.slope.pitch==0);
     NiVector3 delta{original.x-horse.position.x,original.y-horse.position.y,original.z-horse.position.z};
     NiVector3 expected=SlopeVector(world,delta);
     Equal(saddle.m_transformWorld.translate,{horse.position.x+expected.x,horse.position.y+expected.y,horse.position.z+expected.z-2});
     r.brakePose=0;
     assert(!ApplyHorseSlope(r,&horse,&root,world,inverse)&&!r.slopeWritten);
     Equal(saddle.m_transformWorld.translate,original);
    }
    ResetHorseSlope(r);Equal(saddle.m_transformWorld.translate,original);
    r.slopeRoot=reinterpret_cast<UInt32>(&root);r.slope.pitch=0.2f;
    assert(ApplyHorseSlope(r,&horse,&root,world,inverse));
    NiNode foreign;foreign.name="foreign";foreign.m_parent=bone.m_parent;
    foreign.child=&bone;bone.m_parent->child=&foreign;bone.m_parent=&foreign;
    assert(!ApplyHorseSlope(r,&horse,&root,world,inverse));
    assert(r.slopeUnavailable&&!r.slopeWritten);
    Equal(saddle.m_transformWorld.translate,original);
    unsigned beforeForeign=queries;
    UpdateSlope(r,GroundedSignals(),0.1f);assert(queries==beforeForeign);
    bone.m_parent=foreign.m_parent;foreign.m_parent->child=&bone;
    ResetHorseSlope(r);
    Signals signals=GroundedSignals();grade=0.8f;groundDrop=40*scale;
    for(int frame=0;frame<60;++frame)UpdateSlope(r,signals,1.0f/60);
    assert(r.slope.pitch>0.79f && r.slope.height < -39*scale);
    //each real reducer gait must retain support; no animation-slot names are guessed here.
    LivingMount::Params params{900,100,200,90,240,180,900,800,400,350,60,0.8f,0.5f,0.55f,600,550};
    for(float speed:{0.0f,100.0f,250.0f,400.0f,600.0f,900.0f,600.0f,400.0f,100.0f,0.0f,-50.0f}){
     for(float steer:{-1.0f,0.0f,1.0f}){
      LivingMount::State state{};state.speed=speed;state.yawRate=steer*90;
      LivingMount::Input input{};input.forward=speed>0?1.0f:0;input.reverse=speed<0?1.0f:0;
      input.sprint=true;input.steer=steer;
      signals.animationGroup=LivingMount::Step(state,params,input,120,0).animationGroup;
      unsigned before=queries;UpdateSlope(r,signals,0.1f);
      assert(queries==before+3&&Near(r.slope.target,grade)&&Near(r.slope.targetHeight,-groundDrop));
      assert(r.slope.pitch>0.79f&&r.slope.height < -39*scale);
     }
    }
    signals=GroundedSignals();signals.soloBusy=true;
    for(unsigned clip=kSoloWalkStart;clip<=kSoloCanterRight135;++clip){
     Drivables::bank.mountSolo.livingMountSolo=clip;
     unsigned before=queries;UpdateSlope(r,signals,0.1f);
     assert(queries==before+3&&Near(r.slope.target,grade)&&Near(r.slope.targetHeight,-groundDrop));
    }
    Drivables::bank.mountSolo.livingMountSolo=255;signals=GroundedSignals();
    for(unsigned action:{unsigned(kPivotLeft),unsigned(kPivotRight)}){
     r.action.id=action;
     unsigned before=queries;UpdateSlope(r,signals,0.1f);
     assert(queries==before+3&&Near(r.slope.target,grade)&&Near(r.slope.targetHeight,-groundDrop));
    }
    HorseAction::Clear(r.action);
    signals.animationGroup=LivingMount::kJumpLandGroup;
    UpdateSlope(r,signals,0.1f);assert(Near(r.slope.target,grade));
    NiVector3 start=horse.position;
    for(float travelGrade:{-0.8f,0.8f}){
    grade=travelGrade;signals=GroundedSignals();
    for(int frame=0;frame<120;++frame)UpdateSlope(r,signals,1.0f/60);
    for(int hz:{30,60,144}){
     for(float speed:{100.0f,250.0f,400.0f,600.0f,900.0f,-50.0f}){
      LivingMount::State state{};state.speed=speed;
      LivingMount::Input input{};input.forward=speed>0?1.0f:0;input.reverse=speed<0?1.0f:0;input.sprint=true;
      signals.animationGroup=LivingMount::Step(state,params,input,120,0).animationGroup;
      unsigned before=queries;
      for(int frame=0;frame<hz;++frame){
       float advance=speed/hz;
       horse.position.x+=std::sin(heading)*advance;
       horse.position.y+=std::cos(heading)*advance;
       horse.position.z+=std::tan(grade)*advance;
       root.m_transformLocal.translate=horse.position;
       Drivables::UpdateSceneObject(reinterpret_cast<UInt8*>(&root));
       UpdateSlope(r,signals,1.0f/hz);assert(ApplyHorseSlope(r,&horse,&root,world,inverse));
       //flat-authored contact points stay on the same plane as the reference moves.
       for(float footY:{-50.0f,50.0f}){
        NiVector3 local{-2,footY-3,-1.5f};NiVector3 sole;
        Vector(&bone.m_transformWorld.rotate,&sole,&local);
        sole={bone.m_transformWorld.translate.x+sole.x*scale,
         bone.m_transformWorld.translate.y+sole.y*scale,bone.m_transformWorld.translate.z+sole.z*scale};
        float forward=(sole.x-horse.position.x)*std::sin(heading)+(sole.y-horse.position.y)*std::cos(heading);
        float floor=horse.position.z-groundDrop+forward*std::tan(grade);
        assert(std::fabs(sole.z-floor)<0.03f);
       }
      }
      assert(queries>before&&queries<=before+33);
     }
    }
    horse.position=start;root.m_transformLocal.translate=start;
    Drivables::UpdateSceneObject(reinterpret_cast<UInt8*>(&root));
    }
    for(int gate=0;gate<21;++gate){
     signals=GroundedSignals();r.mountHold=r.dismountHold=0;HorseAction::Clear(r.action);
     r.hitActive=false;r.poseEverActive=true;
     Drivables::s_livingMountSwimming=Drivables::s_livingMountJumping=Drivables::s_mountPhase=false;
     Drivables::bank.cfg.mountSlopeAlignment=Drivables::bank.cfg.horseAppearance=1;
     Drivables::bank.mountSolo.livingMountSolo=255;
     //restore a nonzero correction before every exclusion, including the next ride.
     for(int frame=0;frame<60;++frame)UpdateSlope(r,signals,1.0f/60);
     assert(r.slope.pitch>0.79f&&r.slope.height < -39*scale);
     assert(ApplyHorseSlope(r,&horse,&root,world,inverse));
     if(gate==0)signals.grounded=false;
     if(gate==1)signals.airborne=true;
     if(gate==2)signals.controllerValid=false;
     if(gate==3)signals.animationGroup=LivingMount::kJumpStartGroup;
     if(gate==4)r.mountHold=1;
     if(gate==5)r.dismountHold=1;
     if(gate==6)r.action.id=kRear;
     if(gate==7)Drivables::s_livingMountSwimming=true;
     if(gate==8)Drivables::s_mountPhase=true;
     if(gate==9)Drivables::bank.cfg.mountSlopeAlignment=0;
     if(gate==10)Drivables::s_livingMountJumping=true;
     if(gate==11)signals.jumpTakeoff=true;
     if(gate==12)r.action.id=kJumpGallop;
     if(gate==13)r.hitActive=true;
     if(gate==14)signals.animationGroup=LivingMount::kJumpLoopGroup;
     if(gate==15)signals.animationGroup=255;
     if(gate==16)r.poseEverActive=false;
     if(gate==17)Drivables::bank.cfg.horseAppearance=0;
     if(gate>=18){signals.soloBusy=true;Drivables::bank.mountSolo.livingMountSolo=
      gate==18?kSoloAttackFrontLegs:gate==19?kSoloSwimEnter:255;}
     unsigned before=queries;
     for(int frame=0;frame<120;++frame){
      UpdateSlope(r,signals,1.0f/60);ApplyHorseSlope(r,&horse,&root,world,inverse);
     }
     if(gate==4||gate==5||gate==8){
      assert(queries>before&&r.slope.pitch>.79f&&r.slope.height < -39*scale);
     }else{
      assert(queries==before&&r.slope.pitch==0&&r.slope.height==0);
      assert(!r.slopeWritten);Equal(saddle.m_transformWorld.translate,original);
     }
    }
    Drivables::bank.mountSolo.livingMountSolo=255;
    signals=GroundedSignals();frontHit=false;UpdateSlope(r,signals,0.1f);assert(r.slope.target==0 && r.slope.targetHeight==0);frontHit=true;
    centreHit=false;UpdateSlope(r,signals,0.1f);assert(r.slope.targetHeight==0);centreHit=true;
    rearHit=false;UpdateSlope(r,signals,0.1f);assert(r.slope.targetHeight==0);rearHit=true;
    //a cell change must drop the old support even if the scene root is reused.
    UpdateSlope(r,signals,0.1f);assert(r.slope.target!=0);
    TESForm cell;cell.refID=123;horse.parentCell=&cell;frontHit=false;
    UpdateSlope(r,signals,0.01f);assert(r.slope.pitch==0&&r.slope.height==0);
    horse.parentCell=nullptr;frontHit=true;
    //a render call can see replacement 3d before the main loop sees it.
    r.slope.pitch=0.2f;assert(ApplyHorseSlope(r,&horse,&root,world,inverse));
    NiNode replacement;replacement.name="Scene Root";horse.root=&replacement;
    assert(!ApplyHorseSlope(r,&horse,&replacement,world,inverse));
    assert(r.slope.pitch==0&&!r.slopeWritten);
   }
  }
 }
 Terrain();
 std::puts("horse slope scene signs, scale, repeat application, lifecycle and gates passed");
}
'''
#the adapter runs before animation selection; the late slope pass consumes its result.
start = tests.index("int main()")
tests = tests[:start] + tests[start:].replace("UpdateSlope(r,", "Frame(r,")
with TemporaryDirectory() as tmp:
    path = Path(tmp) / "slope.cpp"
    path.write_text(fixture + production + tests)
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]):
        binary = Path(tmp) / "slope"
        subprocess.run(["g++", "-std=c++17", *flags, "-I", str(root), str(path), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
