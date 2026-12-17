"""Exercise bicycle entry continuity, approach and camera through production functions."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def function(path, name):
    source = (ROOT / path).read_text()
    match = re.search(r'\b' + name + r'\([^;{]*\)\s*\{', source)
    start = source.rfind('\n', 0, match.start()) + 1
    end, depth = source.index('{', match.start()) + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'


common = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <cstdint>
using UInt8=uint8_t;using UInt32=uint32_t;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiMatrix33 {
 float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};
 operator float*(){return &cr[0][0];}operator const float*()const{return &cr[0][0];}
};
struct NiAVObject {
 struct Transform {NiMatrix33 rotate;NiVector3 translate;float scale=1;} m_transformLocal,m_transformWorld;
 NiAVObject* m_parent=nullptr;UInt32 m_flags=0;
 void SetHidden(bool h){m_flags=(m_flags&~1u)|unsigned(h);}
};
float Distance(NiVector3 a,NiVector3 b){return std::sqrt((a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y)+(a.z-b.z)*(a.z-b.z));}
void Near(NiVector3 a,NiVector3 b){assert(Distance(a,b)<.001f);}
void Log(const char*,...){}
'''
pose = common + r'''
#include "dynamics/CycleTransition.h"
struct NiFixedString {const char* value;static NiFixedString Intern(const char* s){return {s};}};
struct NiNode:NiAVObject {
 NiAVObject* pelvis=nullptr;
 NiAVObject* GetObjectByName(NiFixedString* key){assert(!std::strcmp(key->value,"Bip01 Pelvis"));return pelvis;}
};
struct BipedAnim {
 enum {kSlot_UpperBody,kSlot_LeftHand,kSlot_RightHand};
 struct {NiAVObject* object=nullptr;} slotData[20];
};
struct Actor {NiNode* root=nullptr;NiNode* GetRefNiNode(){return root;}};
struct PlayerCharacter:Actor {
 bool thirdPerson=true;bool IsThirdPerson(){return thirdPerson;}NiNode* node1stPerson=nullptr;BipedAnim* bipedAnims=nullptr;BipedAnim* bipedAnims1stPerson=nullptr;
 static PlayerCharacter* GetSingleton(){static PlayerCharacter p;return &p;}
};
namespace CycleAnim {bool active=true;CycleTransition::State state;bool Active(){return active;}const auto& Transition(){return state;}}
namespace Drivables {
NiAVObject pelvis;
NiVector3 evaluated;
unsigned updates=0;
void UpdateSceneObject(UInt8* p){
 ++updates;auto node=(NiAVObject*)p;const auto& parent=node->m_parent->m_transformWorld;
 const auto& v=node->m_transformLocal.translate;const auto& m=parent.rotate;
 pelvis.m_transformWorld.translate={evaluated.x+parent.scale*(m.cr[0][0]*v.x+m.cr[0][1]*v.y+m.cr[0][2]*v.z),
 evaluated.y+parent.scale*(m.cr[1][0]*v.x+m.cr[1][1]*v.y+m.cr[1][2]*v.z),
 evaluated.z+parent.scale*(m.cr[2][0]*v.x+m.cr[2][1]*v.y+m.cr[2][2]*v.z)};
}
struct {bool useBodyArms=true;} s_player;
bool s_dbDrawn=false,s_bicycleFirstPersonRootLogged=false;NiNode* s_bicycleFirstPersonRoot=nullptr;
bool weaponHidden=false;NiNode* SetBicycleWeaponCulled(PlayerCharacter*,bool hidden){weaponHidden=hidden;return nullptr;}
'''
pose += function('drivables/VehicleNodes.cpp', 'WorldDeltaToLocal')
pose += function('drivables/RiderAnim.cpp', 'SetBicycleFirstPersonVisible') + '}\n'
source = (ROOT / 'drivables/CycleMountEntry.cpp').read_text()
anchor = (ROOT / 'drivables/MountEntryAnchor.h').read_text()
pose += anchor[anchor.index('namespace Drivables {'):]
pose += source[source.index('namespace Drivables::CycleMountEntry'):]
pose += r"""
namespace HorseEntryTest {
struct Rider { bool player=true; float mountHold=1.5f; bool hitActive=false,deathActive=false,suspended=false,mountClipRunning=false,poseEverActive=false; unsigned mountClip=0; NiAVObject* visualPivot=nullptr; };
Drivables::MountEntryAnchor s_entryAnchor;
constexpr unsigned kClipCount=1;
int s_forms[1]{};
float clipPhase=-1;
int BodyAnimData(Rider&,Actor*){return 0;}
float OwnedPhase(int,int){return clipPhase;}
namespace LivingMount {float Clamp(float x,float lo,float hi){return std::fmax(lo,std::fmin(x,hi));}}
"""
pose += function('drivables/HorseMount.cpp', 'ApplyMountEntryAnchor') + '}\n'
pose += r'''
int main(){
 using namespace Drivables;using namespace CycleMountEntry;
 auto pc=PlayerCharacter::GetSingleton();Actor npc;NiNode root,replaced,first;NiAVObject parent,pivot,part;
 BipedAnim biped;root.pelvis=&pelvis;pc->root=&root;pc->node1stPerson=&first;pc->bipedAnims=&biped;biped.slotData[0].object=&part;
 pivot.m_parent=&parent;parent.m_transformWorld.scale=2;
 parent.m_transformWorld.rotate={0,-1,0,1,0,0,0,0,1};
 const NiVector3 start={100,200,70},target={125,215,98};evaluated=target;
 auto reset=[&](){CycleAnim::active=true;CycleAnim::state={CycleTransition::kMount};pc->root=&root;root.pelvis=&pelvis;
 pelvis.m_transformWorld.translate=start;pivot.m_transformLocal.translate={};Begin(pc);};
 auto frame=[&](){pivot.m_transformLocal.translate={};pelvis.m_transformWorld.translate=evaluated;Apply(pc,&root,&pivot);};
 {
  using namespace HorseEntryTest;
  Rider rider; rider.visualPivot=&pivot;
  for(float side : {-1.f,1.f}) {
   NiVector3 standing={side*51.f,2.f,55.f};
   pelvis.m_transformWorld.translate=standing;s_entryAnchor.Capture(&root);
   float xs[]={1.2f,2.7f,15.7f,37.f,39.f,44.f};
   float zs[]={102.6f,100.4f,84.4f,58.9f,58.0f,64.0f};
   float phases[]={-1.f,0.f,.008f,.016f,.04f,.13f};
   for(unsigned i=0;i<6;++i) {
    clipPhase=phases[i];evaluated={side*xs[i],2.f,zs[i]};
    for(int pass=0;pass<2;++pass){
     pivot.m_transformLocal.translate={};pelvis.m_transformWorld.translate=evaluated;
     rider.mountClipRunning=rider.poseEverActive=i==5 && pass==1;
     assert(ApplyMountEntryAnchor(rider,pc,&root));
     auto at=pelvis.m_transformWorld.translate;
     assert(side*at.x>=39.f && at.z<=64.1f);
     if(i<=1)Near(at,standing);
     if(i==5)Near(at,evaluated);
    }
   }
  }
  assert(!s_entryAnchor.scene);
  evaluated=target;
 }
 for(float hz:{30.f,60.f,144.f}){
  reset();
  for(int i=0;i<20;++i){frame();Near(pelvis.m_transformWorld.translate,start);}
  NiVector3 previous=start;float progress=0;
  for(float t=0;t<.5f;t+=1/hz){
   CycleAnim::state.time=t;CycleAnim::state.seen=true;CycleAnim::state.visible=false;
   frame();auto at=pelvis.m_transformWorld.translate;
   assert(Distance(start,at)+.001f>=progress&&Distance(previous,at)<Distance(start,target)*2/(hz*.35f)+.001f);
   progress=Distance(start,at);previous=at;
   frame();Near(pelvis.m_transformWorld.translate,at);
  }
  Near(pelvis.m_transformWorld.translate,target);
 }
 reset();unsigned before=updates;Apply(&npc,&root,&pivot);Apply(nullptr,&root,&pivot);assert(updates==before);
 frame();Near(pelvis.m_transformWorld.translate,start);
 reset();pc->root=&replaced;Apply(pc,&root,&pivot);pc->root=&root;frame();Near(pelvis.m_transformWorld.translate,target);
 reset();CycleAnim::state.kind=CycleTransition::kDismount;frame();Near(pelvis.m_transformWorld.translate,target);
 reset();CycleAnim::active=false;frame();Near(pelvis.m_transformWorld.translate,target);
 reset();CycleAnim::state.done=true;frame();Near(pelvis.m_transformWorld.translate,target);
 reset();root.pelvis=nullptr;frame();Near(pelvis.m_transformWorld.translate,target);root.pelvis=&pelvis;
 reset();pivot.m_parent=nullptr;frame();Near(pelvis.m_transformWorld.translate,target);pivot.m_parent=&parent;
 reset();pelvis.m_transformWorld.translate.x=NAN;before=updates;Apply(pc,&root,&pivot);assert(updates==before);
 for(bool firstPerson:{false,true}){
  reset();root.SetHidden(true);part.SetHidden(true);SetBicycleFirstPersonVisible(pc,firstPerson);
  assert(!(root.m_flags&1)&&!(part.m_flags&1)&&(first.m_flags&1)&&weaponHidden);
 }
 puts("PASS entry body: queued/EaseIn continuity, 30/60/144 Hz, repeated pose, parent scale/rotation, cancellation, replacement, NPC isolation and visibility");
}
'''

approach = common + r'''
struct TESForm {UInt32 refID=1;bool IsActor(){return true;}};
struct TESObjectREFR:TESForm {NiVector3 position{}; bool IsDeleted(){return false;} bool GetDisabled(){return false;} TESForm* baseForm=this;};
using Actor=TESObjectREFR;
unsigned movementStops=0;
void StopLivingMountMovement(Actor*) { ++movementStops; }
struct BaseProcess {bool IsWeaponOut(){return false;}bool GetWantsWeaponOut(){return false;}};
struct PlayerCharacter {NiVector3 position,rotation;BaseProcess* baseProcess=nullptr;static PlayerCharacter* GetSingleton(){static PlayerCharacter p;return &p;}};
struct Config {bool bicycle=true;} config;
TESObjectREFR vehicle;bool bike=true,car=false,current=true;unsigned teleports=0,refusals=0;
TESForm* LookupForm(unsigned){return &vehicle;}Config* ProfileForForm(unsigned){return &config;}
namespace OneBody {bool IsHull(unsigned){return true;}}
namespace CycleBoarding {bool Available(TESObjectREFR*){return bike;}bool ApproachPoint(TESObjectREFR*,bool,NiVector3& p,float& yaw){p={};yaw=0;return true;}}
namespace HorseMount {bool MountGroundPoint(TESObjectREFR*,Config&,bool,NiVector3& p,float& y){p={};y=0;return true;}}
namespace LivingMount {float WrapAngle(float a){return std::remainder(a,6.283185307f);}}
namespace RideContinuation {int Capture(PlayerCharacter*){return 0;}bool Current(int){return current;}}
namespace ExitClearance { bool clear = true; unsigned probes = 0; bool HorseLane(TESObjectREFR*,const NiVector3&,float,float){++probes;return clear;} }
namespace AiRideEnd {float StandHeight(PlayerCharacter*,TESObjectREFR*,float,float,float z){return z;}}
void HolsterCarDriverWeapon(PlayerCharacter*){}void ClearWalkerVelocity(PlayerCharacter*){}
void SetPlayerControlFlags(PlayerCharacter*,unsigned){}void CornerMessage(const char*){++refusals;}
void SetAngleZ(PlayerCharacter* p,float x,float y,float z){p->rotation={x,y,z};}
void TeleportActor(PlayerCharacter* p,NiVector3 to){++teleports;p->position=to;}
namespace Drivables::RideTransition {
struct State {unsigned phase=5,vehicleID=1;float timer=0;bool acted=false;};
bool approachRight=false,approachWalk=true,approachInPlace=false;float approachLastDistance=-1,approachStall=0,approachYaw=0;
unsigned approachFlags=0;bool approachHorseInput=false, approachHorseAlign=false, approachHorseStopped=false; NiVector3 approachHorseStart;
NiVector3 approachFeet,approachRotation;
namespace HorseWalkingCollision {unsigned target=0; unsigned ApproachHorse(){return target;} void SetApproachHorse(unsigned id){target=id;}}
namespace Access {void CullPlayer(PlayerCharacter*,bool){}}
constexpr float kMountApproachTurn=4;
bool IsCar(TESObjectREFR*){return car;}
bool StandingPoint(TESObjectREFR*,NiVector3& feet,float& yaw){feet={};yaw=0;return true;}
void Finish(State& s){s.phase=0;}
'''
entry = (ROOT / 'drivables/RideEntry.cpp').read_text()
approach += '\n'.join(re.findall(r'\tconstexpr float k(?:Mount|CarTransition|Bicycle)Approach[^;]*;', entry))
approach += function('drivables/RideEntry.cpp', 'HorseApproachPoint')
approach += function('drivables/RideEntry.cpp', 'ApproachSpot')
approach += function('drivables/RideEntry.cpp', 'UpdateApproach') + '}\n'
approach += r'''
int main(){
 using namespace Drivables::RideTransition;auto pc=PlayerCharacter::GetSingleton();
 auto reset=[&](float distance){pc->position={distance,0,0};pc->rotation={};approachRotation={};approachLastDistance=-1;approachStall=0;approachWalk=true;teleports=refusals=0;};
 for(float distance:{13.f,14.f,15.f,19.f,20.f}){
  reset(distance);State s;UpdateApproach(s,1.f/60);assert(s.phase==1&&!teleports&&!approachWalk);assert(pc->position.x==distance);
 }
 reset(40);State s;UpdateApproach(s,.02f);assert(s.phase==5&&!approachWalk&&!teleports);
 for(int i=0;i<60&&s.phase==5;++i)UpdateApproach(s,.02f);
 assert(!s.phase&&refusals==1&&!teleports);
 for(float hz:{30.f,60.f,144.f}){
  reset(100);s={};pc->rotation.z=1.57079633f;
  unsigned turning=0;
  for(int i=0;i<int(hz);++i){UpdateApproach(s,1/hz);assert(s.phase==5&&!refusals);
   if(approachWalk)break;
   assert(approachStall==0);++turning;
  }
  assert(approachWalk&&turning>hz*.5f&&turning<hz);
 }
 for(float yaw:{0.f,1.57f,3.14f,4.7f,6.27f})for(float pitch:{-.5f,0.f,.5f}){
  reset(50);s={};approachRotation={pitch,0,yaw};
  for(int i=0;i<8;++i){pc->position.x=50-4*i;UpdateApproach(s,.02f);assert(s.phase==5);}
  pc->position.x=18;UpdateApproach(s,.02f);assert(s.phase==1&&!teleports);
  Near(pc->rotation,approachRotation);
 }
 bike=false;car=true;reset(13);s={};UpdateApproach(s,.02f);assert(s.phase==5&&approachWalk);
 reset(11);s={};UpdateApproach(s,.02f);assert(s.phase==1&&teleports==2);
 reset(35);s={};for(int i=0;i<60&&s.phase==5;++i)UpdateApproach(s,.02f);assert(s.phase==1&&teleports==2);
 car=false;reset(5);pc->position.y=-20;approachHorseInput=true;s={};UpdateApproach(s,.02f);assert(s.phase==1&&!teleports&&pc->position.x==5);
 for(bool clear:{true,false}){
  reset(14);s={};pc->position.y=-20;approachHorseInput=true;approachHorseAlign=false;approachStall=.46f;approachLastDistance=14;
  ExitClearance::clear=clear;ExitClearance::probes=0;UpdateApproach(s,.02f);
  assert(s.phase==(clear?1u:0u)&&!teleports&&refusals==unsigned(!clear)&&ExitClearance::probes==1);
 }
 approachHorseInput=false;
 bike=true;current=false;reset(15);s={};UpdateApproach(s,.02f);assert(s.phase==5&&!teleports);
 puts("PASS entry approach: reported 13/14/15-unit stalls, earlier arrival, no bicycle snap, obstruction refusal, car/horse preservation and holster cancellation");
}
'''

camera = common + r'''
#include "camera/CameraTransitionMotion.h"
#include "dynamics/CycleTransition.h"
struct Config {bool bicycle=true,motorcycle=false,deckPropulsion=false,riderViewModel=true,bicycleAnimPack=true,livingMount=false,oneBody=false;float seat1stFwd=0,seat1stZ=0;};
struct TESObjectREFR {NiVector3 position,rotation;};
struct PlayerCharacter {NiVector3 position,rotation;static PlayerCharacter* GetSingleton(){static PlayerCharacter p;return &p;}};
namespace DrivingDynamics {float Smooth(float t){return t*t*(3-2*t);}}
namespace Drivables {
struct Session{}s_playerSession;Session* s_cur=&s_playerSession;
'''
state = (ROOT / 'drivables/CameraTransitionApi.h').read_text()
camera += state[state.index('\tstruct CameraTransitionState'):state.index('\n\textern CameraTransitionState')]
camera += r'''
CameraTransitionState s_cameraTransition;
NiVector3 s_lastCameraPosition={0,-100,120},collisionRequest;NiMatrix33 s_lastCameraRotation;bool s_lastCameraValid=true;
unsigned s_povRestoreFrames=0,frame=0;unsigned DrivablesFrame(){return frame;}
NiVector3 CameraTransitionCollisionOffset(NiVector3,float){return collisionRequest;}
struct CameraQuaternion {float w=1,x=0,y=0,z=0;};
'''
camera += '\n'.join(function('drivables/DriveCamera.cpp', n) for n in ('CameraQuaternionFromMatrix',
    'CameraQuaternionSlerp', 'CameraMatrixFromQuaternion', 'BlendCameraRotation', 'BeginCameraTransition', 'ApplyCameraTransition'))
camera += r'''
namespace RideTransition {
struct State {unsigned phase=1;float timer=0;};bool pending=true;unsigned finishes=0;
bool OwnsDoors(State&){return true;}void ApplyDoorPose(State&,float){}
namespace DoorAnimation {float OpenFraction(float,float){return 0;}}
namespace Access {float CarRate(){return 1;}}
float SeatedRiderTransitionSeconds(){return 1.7f;}bool SeatedRiderTransitionActive(){return pending;}
void Finish(State& s){s.phase=0;++finishes;}
'''
camera += function('drivables/RideTransition.cpp', 'FinishFrame') + '}\n}\n'
camera += r'''
int main(){
 using namespace Drivables;using namespace RideTransition;
 TESObjectREFR vehicle;Config config;NiAVObject camera;auto pc=PlayerCharacter::GetSingleton();
 assert(BeginCameraTransition(1,&vehicle,config,false));s_cameraTransition.hold=true;
 pc->position={50,20,3};pc->rotation.z=2;ApplyCameraTransition(&camera,.02f);
 Near(camera.m_transformLocal.translate,{50,-80,123});assert(!std::memcmp(&camera.m_transformLocal.rotate,&s_lastCameraRotation,sizeof(NiMatrix33)));
 ApplyCameraTransition(&camera,.02f);Near(camera.m_transformLocal.translate,{50,-80,123});
 for(float hz:{30.f,60.f,144.f}){
  pc->position={};BeginCameraTransition(1,&vehicle,config,false);
  s_cameraTransition.duration=1.7f;pending=true;State s;unsigned before=finishes;
  float prev=0;unsigned frames=0;
  for(float t=0;t<.7f;t+=1/hz){
   ++frame;FinishFrame(s,1/hz);camera.m_transformLocal.translate={100,-100,120};
   ApplyCameraTransition(&camera,1/hz);++frames;
   assert(std::fabs(camera.m_transformLocal.translate.z-120)<.001f);
   float x=camera.m_transformLocal.translate.x;assert(x>=prev-.001f&&x-prev<10);prev=x;
   assert(s.phase==1&&finishes==before);
  }
  assert(!s_cameraTransition.active);Near(camera.m_transformLocal.translate,{100,-100,120});
  assert(s_cameraTransition.duration==.55f);pending=false;FinishFrame(s,1/hz);assert(s.phase==0&&finishes==before+1);
 }
 BeginCameraTransition(1,&vehicle,config,false);s_cameraTransition.targetReady=true;s_cameraTransition.time=.275f;
 collisionRequest={100,0,0};camera.m_transformLocal.translate={100,-100,120};++frame;ApplyCameraTransition(&camera,.02f);
 auto offset=s_cameraTransition.collision.offset;assert(offset.x>0&&offset.x<=7.21f);
 camera.m_transformLocal.translate={100,-100,120};ApplyCameraTransition(&camera,.02f);Near(offset,s_cameraTransition.collision.offset);
 collisionRequest={};BeginCameraTransition(2,&vehicle,config,false);assert(!s_cameraTransition.bicycleMount&&s_cameraTransition.duration==.74f);
 s_cameraTransition.targetReady=true;s_cameraTransition.time=.37f;camera.m_transformLocal.translate={100,-100,120};++frame;ApplyCameraTransition(&camera,.02f);
 assert(camera.m_transformLocal.translate.z>125);
 for(bool* flag:{&config.motorcycle,&config.deckPropulsion}){*flag=true;BeginCameraTransition(1,&vehicle,config,false);assert(!s_cameraTransition.bicycleMount);*flag=false;}
 config.bicycle=false;BeginCameraTransition(1,&vehicle,config,true);assert(s_cameraTransition.seatPath&&s_cameraTransition.duration==.90f);
 //car and horse mounts filter a one-frame hit or miss like every other transition
 for(bool living:{false,true}){
  config.livingMount=living;BeginCameraTransition(1,&vehicle,config,false);s_cameraTransition.targetReady=true;s_cameraTransition.time=.37f;
  collisionRequest={100,0,0};camera.m_transformLocal.translate={100,-100,120};++frame;ApplyCameraTransition(&camera,.02f);
  float hit=s_cameraTransition.collision.offset.x;assert(hit>0&&hit<=7.21f);
  collisionRequest={};camera.m_transformLocal.translate={100,-100,120};++frame;ApplyCameraTransition(&camera,.02f);
  assert(s_cameraTransition.collision.offset.x>0&&s_cameraTransition.collision.offset.x<hit);
 }
 config.livingMount=false;
 puts("PASS entry camera: approach translation without orbit, .55s direct handover, complete animation/input lock, 30/60/144 Hz, collision filtering on every transition and unchanged exit/car paths");
}
'''

with tempfile.TemporaryDirectory(prefix='cycle-entry-') as directory:
    for name, source in [('body', pose), ('approach', approach), ('camera', camera)]:
        cpp = Path(directory) / (name + '.cpp')
        cpp.write_text(source)
        for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
            exe = cpp.with_suffix('')
            subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)
