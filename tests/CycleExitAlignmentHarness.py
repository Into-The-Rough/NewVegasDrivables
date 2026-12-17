"""Exercise the bicycle and horse exit handoffs against fresh native poses."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
path = root / 'tests/CycleMountPoseHarness.py'
context = {'__file__': str(path)}
exec(compile(path.read_text().split("fixture += r'''")[0], str(path), 'exec'), context)
fixture, function = context['fixture'], context['function']
fixture = fixture.replace('struct Transform {', 'struct Transform { float scale=1;')
fixture = fixture.replace('struct NiAVObject {', """
struct NiFixedString {const char* value=nullptr;static NiFixedString Intern(const char* s){return {s};}
 explicit operator bool() const{return value!=nullptr;}};
struct NiAVObject {const char* name="";
 NiAVObject* GetObjectByName(const NiFixedString* key){
  if(!std::strcmp(name,key->value))return this;
  for(auto child:children)if(auto found=child->GetObjectByName(key))return found;
  return nullptr;
 }
""")
fixture = fixture.replace('struct Actor {};', 'struct Actor {NiVector3 position{};void* parentCell=nullptr;NiNode* root=nullptr;NiNode* GetRefNiNode(){return root;}};')
fixture = fixture.replace('struct BicycleRider {', 'struct BicycleRider {NiNode* sceneRoot=nullptr;NiNode* visualPivot=nullptr;bool visualActive=false,visualMissingLogged=false;int handGrip=0;')
fixture += r'''
#define __cdecl
#include "dynamics/RiderAlignment.h"
using NiTransform=Transform;
namespace Drivables {
const char* kRiderPivotName="pivot";
NiAVObject* FindNode(NiNode* node,const char* name){if(!node)return nullptr;if(!std::strcmp(node->name,name))return node;for(auto child:node->children)if(auto found=FindNode(child,name))return found;return nullptr;}
UInt8* Find(UInt8* node,const char* name){return (UInt8*)FindNode((NiNode*)node,name);}
void MakeZ(NiMatrix33* out,float angle){*out={std::cos(angle),-std::sin(angle),0,std::sin(angle),std::cos(angle),0,0,0,1};}
uintptr_t kAddr_GetObjectByName=(uintptr_t)&Find,kAddr_MakeZRotation=(uintptr_t)&MakeZ;
bool IsPlayerRider(Actor* actor){return actor==PlayerCharacter::GetSingleton();}
BicycleRider s_player;
struct { unsigned releases=0; void Release(){++releases;} } s_driverSeatScale;
struct Bank{bool driving=false;struct {bool livingMount=false;}cfg;NiNode* seatedRiderSceneRoot=nullptr;NiAVObject* seatedRiderVisualPivot=nullptr;bool seatedRiderVisualActive=false;int carAnim=0;}s_playerSession;
namespace CarAnim{bool TransitionAvailable(int){return false;}}
namespace HorseExitPose {void Clear(Actor*,NiNode*,NiAVObject*);}
void RefreshSeatedRiderPivot(Bank&,Actor*){}
void RefreshBicycleRiderNodes(BicycleRider& rider,NiNode* root){if(root==rider.sceneRoot)rider.visualPivot=FindNode(root,kRiderPivotName);}
void RestoreBicycleHandGrip(int,Actor*){}void RestoreMotorcycleGrip(BicycleRider&,Actor*){}
NiVector3 WorldDeltaToLocal(NiAVObject* node,NiVector3 v){auto m=node->m_transformWorld.rotate;for(int i=0;i<3;++i)for(int j=i+1;j<3;++j){float t=m.cr[i][j];m.cr[i][j]=m.cr[j][i];m.cr[j][i]=t;}return Rotate(m,v);}
static NiNode* s_driverExitRoot=nullptr;
static NiTransform s_driverExitAnchor;
static NiVector3 s_driverExitRestPelvis,s_driverExitFullPelvis,s_seatedRiderRestPelvis,s_seatedRiderRestSpine;
static NiNode* s_seatedRiderRestRoot=nullptr;
static bool s_seatedRiderRestValid=false;
static float s_driverAlignmentWeight=0;
typedef unsigned long DWORD;
static DWORD s_tick=0;
DWORD GetTickCount(){return s_tick;}
static DWORD s_driverExitStart=0;
constexpr float kDriverExitFadeSeconds=1.5f;
'''
feature = (root / 'drivables/HorseExitContact.cpp').read_text()
feature = feature[feature.index('namespace Drivables::HorseExitContact'):].replace('namespace Drivables::HorseExitContact', 'namespace HorseExitContact')
feature = feature.replace(function(feature, 'Bone'), 'NiAVObject* Bone(NiNode* root, const char* key){return FindNode(root,key);}')
fixture += 'using TESObjectCELL=void; namespace VehicleProfiles { unsigned long long gen=0; auto LifetimeGeneration(){return gen;} } namespace AiRideEnd{constexpr float kStandLift=5;}\n'
fixture = '#include <algorithm>\n' + fixture + feature
pose = (root / "drivables/HorseExitPose.cpp").read_text()
fixture += "}\n" + pose[pose.index("namespace Drivables::HorseExitPose {"):] + "\nnamespace Drivables {\n"
source = (root / 'drivables/RiderAnim.cpp').read_text()
fixture += '\n'.join(function(source, name) for name in ('ClearSeatedRiderRest', 'CaptureSeatedRiderRest',
                     'ClearDriverExitBlend', 'BeginSeatedRiderExitBlend', 'BeginHorseRiderExitBlend', 'ApplySeatedRiderExitBlend', 'NeutralizeBicycleRiderVisual'))
fixture += r'''
}
using namespace Drivables;
void Near(NiVector3 a,NiVector3 b){assert(std::fabs(a.x-b.x)<.0001f&&std::fabs(a.y-b.y)<.0001f&&std::fabs(a.z-b.z)<.0001f);}
void AssertAngle(const NiAVObject& n,float a){auto& m=n.m_transformLocal.rotate;assert(std::fabs(std::atan2(m.cr[1][0],m.cr[0][0])-a)<.0001f);}
int main(){
 NiNode root,pivot,pelvis,spine;
 root.children={&pivot};pivot.m_parent=&root;pivot.name=kRiderPivotName;
 pivot.children={&pelvis,&spine};pelvis.m_parent=spine.m_parent=&pivot;
 pelvis.name="Bip01 Pelvis";spine.name="Bip01 Spine";
 auto pc=PlayerCharacter::GetSingleton();pc->root=&root;
 CaptureSeatedRiderRest(pc);assert(s_seatedRiderRestValid);
 s_player.sceneRoot=&root;s_player.visualPivot=&pivot;s_player.visualActive=true;
 pivot.m_transformLocal.translate={0,-26,6};pelvis.m_transformLocal.translate={-14,-.26f,-6};
 UpdateSceneObject((UInt8*)&root);NiVector3 final=pelvis.m_transformWorld.translate;
 CycleAnim::transition={CycleTransition::kDismount};
 BeginSeatedRiderExitBlend(pc);assert(s_driverExitRoot==&root);
 root.m_transformLocal.translate=final;UpdateSceneObject((UInt8*)&root);
 assert(NeutralizeBicycleRiderVisual(s_player,pc));
 Near(pelvis.m_transformWorld.translate,final);assert(!s_player.visualActive && s_driverSeatScale.releases==1);
 //ride teardown discards its baseline, the captured exit keeps its own copy
 ClearSeatedRiderRest();CycleAnim::active=false;
 for(int i=10;i>=0;--i){float weight=i/10.f;pelvis.m_transformLocal.translate={-14*weight,-.26f*weight,-6*weight};
  ApplySeatedRiderExitBlend(pc);UpdateSceneObject((UInt8*)&root);Near(pelvis.m_transformWorld.translate,final);}
 assert(!s_driverExitRoot);Near(pivot.m_transformLocal.translate,{});
 //a replaced root ends the handoff without touching the former skeleton
 s_driverExitRoot=&root;pc->root=nullptr;ApplySeatedRiderExitBlend(pc);assert(!s_driverExitRoot);
 pc->root=&root;s_seatedRiderRestValid=false;CycleAnim::active=true;
 BeginSeatedRiderExitBlend(pc);assert(!s_driverExitRoot);
 //a later pose that moves the pelvis back toward the seat (prone) cannot raise the hold, the fade ends it
 pelvis.m_transformLocal.translate={};CaptureSeatedRiderRest(pc);assert(s_seatedRiderRestValid);
 pelvis.m_transformLocal.translate={-14,-.26f,-6};s_player.visualActive=true;s_tick=5000;
 BeginSeatedRiderExitBlend(pc);assert(s_driverExitRoot==&root);
 pelvis.m_transformLocal.translate={-7,-.13f,-3};ApplySeatedRiderExitBlend(pc);
 assert(std::fabs(s_driverAlignmentWeight-.5f)<.001f);
 pelvis.m_transformLocal.translate={-14,-.26f,-6};ApplySeatedRiderExitBlend(pc);
 assert(std::fabs(s_driverAlignmentWeight-.5f)<.001f);
 s_tick=5000+1200;ApplySeatedRiderExitBlend(pc);assert(s_driverExitRoot&&s_driverAlignmentWeight<.21f);
 s_tick=5000+1500;ApplySeatedRiderExitBlend(pc);assert(!s_driverExitRoot);Near(pivot.m_transformLocal.translate,{});
 NiNode wrapper,left,right;
 wrapper.name="Bip01 NonAccum";left.name="Bip01 L Toe0";right.name="Bip01 R Toe0";
 wrapper.m_parent=&pivot;pelvis.m_parent=&wrapper;left.m_parent=&pelvis;right.m_parent=&pelvis;
 pivot.children={&wrapper};wrapper.children={&pelvis};pelvis.children={&left,&right};
 root.m_transformLocal.translate={};pivot.m_transformLocal.translate={0,0,100};
 pelvis.m_transformLocal.translate={0,-40,-48};left.m_transformLocal.translate={0,0,-54};
 right.m_transformLocal.translate={0,0,-35};UpdateSceneObject((UInt8*)&root);
 s_playerSession.driving=true;s_playerSession.cfg.livingMount=true;ClearSeatedRiderRest();
 BeginHorseRiderExitBlend(pc,{0,-40,5});assert(HorseExitContact::Active());
 ApplySeatedRiderExitBlend(pc);assert(s_driverExitRoot==&root);
 pivot.m_transformLocal.translate={};pc->position={0,-40,5};root.m_transformLocal.translate=pc->position;
 UpdateSceneObject((UInt8*)&root);s_playerSession.driving=false;ApplySeatedRiderExitBlend(pc);
 assert(HorseExitContact::Applied());Near(left.m_transformWorld.translate,{0,-40,0});
 pc->position.z=-50;root.m_transformLocal.translate.z=-50;UpdateSceneObject((UInt8*)&root);ApplySeatedRiderExitBlend(pc);
 assert(std::fabs(left.m_transformWorld.translate.z+50)<.001f);
 pc->position={8,-36,1};root.m_transformLocal.translate=pc->position;pelvis.m_transformLocal.translate={};
 wrapper.m_transformLocal.translate.z=25;UpdateSceneObject((UInt8*)&root);ApplySeatedRiderExitBlend(pc);
 assert(std::fabs(left.m_transformWorld.translate.z)<.001f);
 left.m_transformLocal.translate.z=-65;wrapper.m_transformLocal.translate.z=60;UpdateSceneObject((UInt8*)&root);
 ApplySeatedRiderExitBlend(pc);assert(HorseExitContact::Active()&&std::fabs(left.m_transformWorld.translate.z)<.001f);
 left.m_transformLocal.translate.z=-54;UpdateSceneObject((UInt8*)&root);ApplySeatedRiderExitBlend(pc);
 assert(!HorseExitContact::Active()&&!s_driverExitRoot);
 Near(pivot.m_transformLocal.translate,{});
 s_playerSession.driving=true;BeginHorseRiderExitBlend(pc,{8,-36,1});assert(s_driverExitRoot==&root);
 pivot.m_transformLocal.translate={19,3,7};
 ++VehicleProfiles::gen;s_playerSession.driving=false;ApplySeatedRiderExitBlend(pc);
 assert(!HorseExitContact::Active());Near(pivot.m_transformLocal.translate,{19,3,7});
 //native pelvis and wrapper can reach idle in one frame while the body still faces the stirrup
 wrapper.children.push_back(&spine);spine.m_parent=&wrapper;
 for(float angle:{-1.75f,1.54f}){
  s_tick+=500;s_playerSession.driving=true;
  pc->position={0,0,5};root.m_transformLocal.translate=pc->position;
  MakeZ(&root.m_transformLocal.rotate,0);MakeZ(&pivot.m_transformLocal.rotate,angle);
  pivot.m_transformLocal.translate={0,0,100};wrapper.m_transformLocal.translate={};
  pelvis.m_transformLocal.translate={0,-40,-48};left.m_transformLocal.translate={0,0,-54};
  UpdateSceneObject((UInt8*)&root);NiVector3 stand=left.m_transformWorld.translate;stand.z=5;
  MakeZ(&spine.m_transformLocal.rotate,.7f);UpdateSceneObject((UInt8*)&root);
  BeginHorseRiderExitBlend(pc,stand);s_playerSession.driving=false;s_tick+=500;
  MakeZ(&spine.m_transformLocal.rotate,-.3f);
  pc->position=stand;root.m_transformLocal.translate=stand;pivot.m_transformLocal.translate={};
  MakeZ(&pivot.m_transformLocal.rotate,0);wrapper.m_transformLocal.translate.z=54;pelvis.m_transformLocal.translate={};
  UpdateSceneObject((UInt8*)&root);ApplySeatedRiderExitBlend(pc);AssertAngle(pivot,angle);AssertAngle(spine,.7f);
  s_tick+=150;ApplySeatedRiderExitBlend(pc);AssertAngle(pivot,angle*.5f);AssertAngle(spine,.2f);
  NiVector3 held=left.m_transformWorld.translate;ApplySeatedRiderExitBlend(pc);Near(left.m_transformWorld.translate,held);
  s_tick+=350;ApplySeatedRiderExitBlend(pc);assert(!s_driverExitRoot);
  AssertAngle(pivot,0);AssertAngle(spine,-.3f);Near(pivot.m_transformLocal.translate,{});
 }
 puts("PASS both exit sides ease the body heading after native contact releases");
 puts("PASS horse exit preserves ground contact after teleport, stale NonAccum, native pose and capsule settling");
 puts("PASS bicycle exit anchor survives capsule teleport and rider teardown, fades with native pelvis, only falls, ends with its fade and rejects lost roots/baselines");
}
'''
with tempfile.TemporaryDirectory(prefix='cycle-exit-alignment-') as directory:
    cpp, exe = Path(directory) / 'exit.cpp', Path(directory) / 'exit'
    cpp.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-no-pie',
                    '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
