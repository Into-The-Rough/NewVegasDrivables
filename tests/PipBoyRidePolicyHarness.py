"""The seated Pip-Boy skips the arm raise and lower only for the game's own clip."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/PipBoyRide.cpp').read_text()
#both hooks decide through the one predicate, and the predicate reads the clip name
assert source.count('HoldsOwnPipBoyArm(arms)') == 2 and 'PipBoyRidePolicy::OwnArmClip(arm->sequenceName)' in source
def function(signature):
 start = source.index(signature)
 return source[start:source.index('\n\t}', start) + 3]

checks = r'''
#include <cassert>
#include <cstdio>
#include "drivables/PipBoyRidePolicy.h"
using Drivables::PipBoyRidePolicy::OwnArmClip;
#include <cmath>
#include <limits>
namespace PipBoyRidePolicy = Drivables::PipBoyRidePolicy;
using UInt32=unsigned;
using SInt32=int;
#define __fastcall
struct Vec {float x=0,y=0,z=0;};
using NiVector3=Vec;
struct Rot {float cr[3][3];};
struct Obj {struct {Vec translate;Rot rotate;} m_transformWorld{};};
using NiAVObject=Obj;
using NiCamera=Obj;
struct NiFixedString {static NiFixedString Intern(const char*){return {};}};
struct NiNode {unsigned m_flags=0;Obj* marker;Obj* GetObjectByName(NiFixedString*){return marker;}};
struct AnimData {};
struct PlayerCharacter {
 NiNode* node1stPerson; AnimData* animData1stPerson;
 static PlayerCharacter* GetSingleton();
};
struct SceneGraph {Obj* camera;};
SceneGraph* graph;
auto kSceneGraph=&graph;
constexpr float kArmInViewDistance=8;
constexpr int kSequenceStateHit=1;
PlayerCharacter pc;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &pc;}
int nativeState=0,settles=0;
bool seated=true,ownClip=true;
bool Seated(){return seated;}
bool HoldsOwnPipBoyArm(AnimData*){return ownClip;}
bool SettleArm(AnimData*){++settles;return true;}
int s_originalState(AnimData*,unsigned){return nativeState;}
void Log(const char*,...){}
''' + function('static bool ArmCameraReady(') + '\n' + function('static SInt32 __fastcall OpenWait(') + r'''
void CheckCamera(){
 //world matrices captured immediately before the instant hit on three consecutive opens
 const Rot camera[] = {
  {{{-.0820f,-.0165f,.9965f},{.9770f,.1963f,.0837f},{-.1970f,.9804f,0}}},
  {{{-.0587f,-.0420f,.9974f},{.8115f,.5798f,.0722f},{-.5813f,.8137f,0}}},
  {{{-.2836f,-.2141f,.9347f},{.7460f,.5632f,.3553f},{-.6026f,.7981f,0}}}
 };
 const Rot marker[] = {
  {{{0.9965f,-0.0820f,-0.0165f},{0.0837f,0.9768f,0.1970f},{0.0000f,-0.1977f,0.9803f}}},
  {{{0.9975f,-0.0688f,-0.0142f},{0.0703f,0.9768f,0.2021f},{0.0000f,-0.2026f,0.9793f}}},
  {{{0.9348f,-0.3471f,-0.0758f},{0.3552f,0.9133f,0.1994f},{0.0000f,-0.2133f,0.9770f}}}
 };
 Obj cam,mark; NiNode root{0,&mark}; SceneGraph scene{&cam}; AnimData arms;
 graph=&scene;pc={&root,&arms};
 for(int i=0;i<3;++i){
  cam.m_transformWorld.rotate=camera[i];mark.m_transformWorld.rotate=marker[i];
  settles=0;
  assert(OpenWait(&arms,nullptr,2)==(i==0 ? kSequenceStateHit : nativeState));
  assert(settles==(i==0));
 }
 //let the original hit pass through while the camera is still wrong
 nativeState=kSequenceStateHit;
 assert(OpenWait(&arms,nullptr,2)==kSequenceStateHit && settles==0);
 nativeState=0;
 cam.m_transformWorld.rotate=camera[0];mark.m_transformWorld.rotate=marker[0];
 mark.m_transformWorld.translate.z=10;
 assert(OpenWait(&arms,nullptr,2)==0 && settles==0);
 mark.m_transformWorld.translate.z=0;
 ownClip=false;assert(OpenWait(&arms,nullptr,2)==0 && settles==0);ownClip=true;
 seated=false;assert(OpenWait(&arms,nullptr,2)==0 && settles==0);seated=true;
 root.m_flags=1;assert(OpenWait(&arms,nullptr,2)==0 && settles==0);root.m_flags=0;
 cam.m_transformWorld.rotate.cr[2][1]=std::numeric_limits<float>::quiet_NaN();
 assert(OpenWait(&arms,nullptr,2)==0 && settles==0);
 cam.m_transformWorld.rotate=camera[0];
 assert(OpenWait(&arms,nullptr,2)==kSequenceStateHit && settles==1);
 puts("captured good open, two chase-camera opens, delayed alignment, native hit and unmodified bypasses passed");
}
int main(){
 CheckCamera();
 //names as the engine reports them in the developer log
 assert(OwnArmClip("Characters\\_1stPerson\\Locomotion\\Male\\PipBoy.kf"));
 assert(OwnArmClip("characters\\_1stperson\\locomotion\\female\\pipboyfemale.kf"));
 assert(OwnArmClip("Characters\\_1stPerson\\mtidle.kf"));
 //kNVSE override folders, legacy suffixed folders, script-played paths
 assert(!OwnArmClip("animgroupoverride\\eapipboy\\_1stperson\\locomotion\\male\\pipboy.kf"));
 assert(!OwnArmClip("characters\\_1stperson_stop_b2\\mtidle.kf"));
 assert(!OwnArmClip("characters\\_1stperson_move\\mtidle.kf"));
 assert(!OwnArmClip("ea_pipboyo_m.kf"));
 assert(!OwnArmClip("Meshes\\Characters\\_1stPerson\\IdleAnims\\Drivables\\SpecialIdle_DrvMotorcycleArms.kf"));
 assert(!OwnArmClip("Characters\\_1stPerson"));
 assert(!OwnArmClip(""));
 assert(!OwnArmClip(nullptr));
 puts("pipboy ride: own clips skip the arm, override folders, suffixed folders, script paths and unnamed clips play in full");
}
'''
with TemporaryDirectory() as temp:
 cpp = Path(temp) / 'policy.cpp'; exe = Path(temp) / 'policy'
 cpp.write_text(checks)
 subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
 subprocess.run([str(exe)], check=True)
