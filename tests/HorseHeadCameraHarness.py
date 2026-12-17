"""exercise mounted head positioning and viewmodel alignment without the game."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
camera = (root / "drivables/DriveCamera.cpp").read_text()
horse = (root / "drivables/HorseMount.cpp").read_text()


def block(text, name):
    start = text.index(name)
    end = text.index("{", start) + 1
    depth = 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


helpers = camera[camera.index("\tstatic bool HorseCameraLocalPosition"):
                 camera.index("\n\tint __fastcall CameraUpdateHook")]
shared = (root / "camera/RiderFirstPerson.cpp").read_text()
eye = "namespace Drivables::RiderFirstPerson {\n" + block(shared, "bool EyePosition(") + "}\n"
head = block(horse, "bool FirstPersonCameraPosition(")
start = camera.index("\t\tPlayerCharacter* horsePC = s_driving")
gate = camera[camera.index("bool mountedDialogue ="):camera.index("bool shotAllowed =")]
prepare = camera[start:camera.index("\t\tif (!mountedDialogue) ApplyCameraTransition", start)]
align = block(camera, "if (horseHeadCamera) {")
finish = block(camera, "if (horsePC && !horseVisualPrepared) {")

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <initializer_list>
#include <xmmintrin.h>
using UInt8=unsigned char;
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3()=default;
 NiVector3(float x,float y,float z):x(x),y(y),z(z){}
 NiVector3(__m128 v){SetPS(v);}
 __m128 PS() const{return _mm_set_ps(0,z,y,x);}
 void SetPS(__m128 v){float f[4];_mm_storeu_ps(f,v);x=f[0];y=f[1];z=f[2];}
};
struct NiMatrix33 {
 float m[3][3]={{1,0,0},{0,1,0},{0,0,1}};
 __m128 operator*(__m128 value) const {
  NiVector3 v(value);
  return _mm_set_ps(0,m[2][0]*v.x+m[2][1]*v.y+m[2][2]*v.z,
   m[1][0]*v.x+m[1][1]*v.y+m[1][2]*v.z,m[0][0]*v.x+m[0][1]*v.y+m[0][2]*v.z);
 }
};
struct NiTransform {
 NiMatrix33 rotate;
 NiVector3 translate;
 float scale=1;
 void GetInverse(NiTransform& out) const {
  out.scale=1/scale;
  for(int i=0;i<3;++i)for(int j=0;j<3;++j)out.rotate.m[i][j]=rotate.m[j][i];
  out.translate.SetPS((out.rotate*translate.PS())*_mm_set_ps1(-out.scale));
 }
};
struct NiFixedString {const char* str;static NiFixedString Intern(const char* s){return {s};}};
struct NiAVObject {
 NiAVObject* m_parent=nullptr;
 NiTransform m_transformLocal,m_transformWorld;
 NiAVObject* marker=nullptr;
 NiAVObject* GetObjectByName(NiFixedString* name){assert(!std::strcmp(name->str,"Camera1st"));return marker;}
};
using NiNode=NiAVObject;
NiNode body,headNode,fp,marker,renderCamera,camParent,fpParent;
struct PlayerCharacter {
 bool third=false;
 NiVector3 position,rotation;
 NiNode* node1stPerson=&fp;
 static PlayerCharacter* GetSingleton();
 bool IsThirdPerson(){return third;}
 NiNode* GetRefNiNode(){return &body;}
} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
struct TESObjectREFR {NiVector3 rotation;bool IsActor(){return true;}};
struct Actor:TESObjectREFR {} mount;
struct AnimData {NiNode* nHead=&headNode;} anim;
struct Rider {bool active=true,visualActive=true;int lastPOV=2;NiNode* riderSceneRoot=&body;} s_player;
enum {kMountedBodyView=2,kMountedWeaponView=3,kMountingView=4};
bool animAvailable=true;
AnimData* BodyAnimData(Rider&,PlayerCharacter*){return animAvailable?&anim:nullptr;}
NiVector3 nextHead{12,24,145};
unsigned bodyUpdates=0,armUpdates=0,gunUpdates=0;
bool poseReady=true;
bool mounting=false;
void Publish(NiAVObject* n){
 if(n->m_parent){auto& p=n->m_parent->m_transformWorld;
  n->m_transformWorld.translate.SetPS((p.rotate*n->m_transformLocal.translate.PS())*_mm_set_ps1(p.scale)+p.translate.PS());
 }else n->m_transformWorld.translate=n->m_transformLocal.translate;
}
bool foreignWrite=false;
void UpdateSceneObject(UInt8* node){
 auto n=reinterpret_cast<NiAVObject*>(node);assert(n==&fp);++armUpdates;
 Publish(n);Publish(&marker);
 if(foreignWrite)n->m_transformLocal.translate={99,98,97};
}
struct {bool livingMount=true,riderViewModel=true;float mountVisualYaw=0,seat1stCameraZOffset=-180;} s_cfg;
bool s_driving=true,s_aiDriving=false;
struct {bool& driving;decltype(s_cfg)& cfg;} s_playerSession{s_driving,s_cfg};
struct DialogMenu {static inline bool open=false; static bool Get(){return open;}};
#include "drivables/MountSeat.h"
struct {struct {NiVector3 cameraOffset;bool bodySeat=false;} riderSeat;Drivables::MountSeat::State mountSeat;} bank;
auto s_cur=&bank;
bool HasExposedRider(decltype(s_cfg) const& cfg){return cfg.livingMount;}
bool SeatsOpenCabDriver(decltype(s_cfg) const&){return false;}
TESObjectREFR* ResolveVehicleRef(){return &mount;}
void SyncVehicleNode(Actor*,float){}
namespace LivingMount {float VisualYaw(float a,float b){return a+b;}}
struct VATSCameraData {int mode=0;static VATSCameraData* Get(){static VATSCameraData d;return &d;}};
void Log(const char*,...){}
namespace HorseGunPose {void Apply(PlayerCharacter*){++gunUpdates;}}
'''

horse_support = r'''
bool Active(){return s_player.active;}
bool ApplyVisual(PlayerCharacter*){
 ++bodyUpdates;headNode.m_transformWorld.translate=nextHead;
 s_player.lastPOV=poseReady?(mounting?4:2):0;return poseReady;
}
void ApplyFallbackVisual(PlayerCharacter*){s_player.lastPOV=0;}
'''

tests = r'''
bool Close(NiVector3 a,NiVector3 b){return std::fabs(a.x-b.x)<.002f&&std::fabs(a.y-b.y)<.002f&&std::fabs(a.z-b.z)<.002f;}
NiVector3 ExpectedEye(){return {nextHead.x,nextHead.y+14,nextHead.z+6};}
void Reset(){
 body={};headNode={};fp={};marker={};renderCamera={};camParent={};fpParent={};
 player={};anim={};s_player={};s_cfg={};bank={};
 s_driving=true;s_aiDriving=false;poseReady=animAvailable=true;foreignWrite=mounting=false;
 VATSCameraData::Get()->mode=0;bodyUpdates=armUpdates=gunUpdates=0;
 nextHead={12,24,145};headNode.m_transformWorld.translate=nextHead;
 fp.m_transformLocal.translate={5,10,260};marker.m_transformLocal.translate={0,4,110};
 marker.m_parent=&fp;fp.marker=&marker;Publish(&fp);Publish(&marker);
 renderCamera.m_transformLocal.translate={5,14,370};Publish(&renderCamera);
}
int main(){
 Reset();Step();assert(Close(renderCamera.m_transformWorld.translate,ExpectedEye()));
 assert(Close(marker.m_transformWorld.translate,ExpectedEye()));
 assert(Close(fp.m_transformLocal.translate,{5,10,260}));
 assert(bodyUpdates==1&&armUpdates==1&&!gunUpdates);
 for(int i=0;i<100;++i)Step();
 assert(Close(renderCamera.m_transformWorld.translate,ExpectedEye()));
 assert(Close(marker.m_transformWorld.translate,ExpectedEye()));
 assert(Close(fp.m_transformLocal.translate,{5,10,260}));
 nextHead={70,-20,166};Step();assert(Close(marker.m_transformWorld.translate,ExpectedEye()));
 Reset();camParent.m_transformWorld.translate={100,-200,30};camParent.m_transformWorld.scale=2;
 camParent.m_transformWorld.rotate.m[0][0]=camParent.m_transformWorld.rotate.m[1][1]=0;
 camParent.m_transformWorld.rotate.m[0][1]=-1;camParent.m_transformWorld.rotate.m[1][0]=1;
 renderCamera.m_parent=&camParent;
 fpParent.m_transformWorld=camParent.m_transformWorld;fpParent.m_transformWorld.scale=-.5f;
 fp.m_parent=&fpParent;Publish(&fp);Publish(&marker);
 Step();assert(Close(renderCamera.m_transformWorld.translate,ExpectedEye()));
 assert(Close(marker.m_transformWorld.translate,ExpectedEye()));
 assert(Close(fp.m_transformLocal.translate,{5,10,260}));
 Reset();Step(.5f);assert(Close(marker.m_transformWorld.translate,renderCamera.m_transformWorld.translate));
 assert(!Close(renderCamera.m_transformWorld.translate,ExpectedEye()));
 for(bool third:{false,true})for(bool viewModel:{false,true}){
  Reset();player.third=third;s_cfg.riderViewModel=viewModel;DialogMenu::open=true;
  for(int i=0;i<30;i++){
   nextHead.z+=4;Step();assert(Close(renderCamera.m_transformWorld.translate,{5,14,370}));
   assert(!armUpdates&&bodyUpdates==unsigned(i+1));
  }
  DialogMenu::open=false;Step();
  if(!third&&viewModel)assert(armUpdates==1&&Close(renderCamera.m_transformWorld.translate,ExpectedEye()));
 }
 for(bool bodySeat:{false,true}){
  Reset();s_cfg.livingMount=false;bank.riderSeat.bodySeat=bodySeat;bank.riderSeat.cameraOffset={40,20,90};
  DialogMenu::open=true;Step();assert(Close(renderCamera.m_transformWorld.translate,{5,14,370}));
  DialogMenu::open=false;Step();assert(Close(renderCamera.m_transformWorld.translate,bodySeat?NiVector3{45,34,460}:NiVector3{5,14,190}));
 }
 Reset();player.third=true;Step();assert(Close(renderCamera.m_transformWorld.translate,{5,14,370}));
 assert(!armUpdates&&bodyUpdates==1);
 Reset();s_cfg.riderViewModel=false;Step();assert(Close(renderCamera.m_transformWorld.translate,{5,14,190}));
 assert(!armUpdates);
 Reset();poseReady=false;Step();assert(!armUpdates&&bodyUpdates==1);
 assert(Close(renderCamera.m_transformWorld.translate,{5,14,190}));
 Reset();bank.mountSeat.firstPersonLift=182.5f;renderCamera.m_transformLocal.translate.z=187.5f;
 poseReady=false;Step();assert(Close(renderCamera.m_transformWorld.translate,{5,14,190}));
 poseReady=true;Step();assert(Close(renderCamera.m_transformWorld.translate,ExpectedEye()));
 DialogMenu::open=true;renderCamera.m_transformLocal.translate={1,2,120};Step();
 assert(Close(renderCamera.m_transformWorld.translate,{1,2,120}));DialogMenu::open=false;
 Reset();animAvailable=false;Step();assert(!armUpdates);
 Reset();VATSCameraData::Get()->mode=1;Step();assert(!armUpdates);
 Reset();player.node1stPerson=nullptr;Step();assert(!armUpdates&&Close(renderCamera.m_transformWorld.translate,ExpectedEye()));
 Reset();fp.marker=nullptr;Step();assert(!armUpdates);
 Reset();camParent.m_transformWorld.scale=0;renderCamera.m_parent=&camParent;Step();assert(!armUpdates);
 Reset();nextHead.x=std::numeric_limits<float>::quiet_NaN();Step();assert(!armUpdates);
 Reset();foreignWrite=true;Step();assert(Close(fp.m_transformLocal.translate,{99,98,97}));
 Reset();Step();player.third=true;Publish(&fp);Publish(&marker);
 assert(Close(marker.m_transformWorld.translate,{5,14,370}));
 NiVector3 out;assert(!HorseMount::FirstPersonCameraPosition(&player,out));
 player.third=false;s_player.active=false;assert(!HorseMount::FirstPersonCameraPosition(&player,out));
 Reset();mounting=true;Step();assert(Close(renderCamera.m_transformWorld.translate,ExpectedEye()));
 assert(s_player.lastPOV==kMountingView);
 Reset();player.rotation.z=1.57079632679f;Step();assert(Close(renderCamera.m_transformWorld.translate,{26,24,151}));
 player.rotation.x=1.5f;Step();assert(Close(renderCamera.m_transformWorld.translate,{26,24,151}));
 player.rotation.z=-1.57079632679f;Step();assert(Close(renderCamera.m_transformWorld.translate,{-2,24,151}));
 Reset();headNode.m_transformWorld.scale=.001f;body.m_transformWorld.scale=2;Step();
 assert(Close(renderCamera.m_transformWorld.translate,{12,52,157}));
 Reset();body.m_transformWorld.scale=0;Step();assert(!armUpdates);
 Reset();player.rotation.z=std::numeric_limits<float>::quiet_NaN();Step();assert(!armUpdates);
 Reset();anim.nHead=nullptr;Step();assert(!armUpdates);
 Reset();s_player.riderSceneRoot=nullptr;Step();assert(!armUpdates);
 puts("horse eye camera: neck clearance, view yaw, body scale, complete mounting view, parents, viewmodel alignment, no drift and fallbacks passed");
}
'''

step = "void Step(float weight=1){\nvoid* cameraNode=&renderCamera;\nPlayerCharacter* bicyclePC=s_cfg.livingMount||bank.riderSeat.bodySeat?nullptr:&player;bool bicycleThirdPerson=player.third;bool riderHeadCamera=false;\n"
step += gate + prepare
step += "renderCamera.m_transformLocal.translate.z=370+(renderCamera.m_transformLocal.translate.z-370)*weight;\nPublish(&renderCamera);\n"
step += align + "\n" + finish + "\n}\n"
with TemporaryDirectory(prefix="horse-head-camera-") as tmp:
    cpp, exe = Path(tmp) / "camera.cpp", Path(tmp) / "camera"
    cpp.write_text(fixture + eye + "namespace HorseMount {\n" + head + horse_support + "}\n" + helpers + step + tests)
    subprocess.run(["g++", "-std=c++17", "-O1", "-fsanitize=undefined", "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
