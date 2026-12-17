"""Production seated/bicycle eye anchoring and owning head-mask contract."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
header = (root / 'camera/RiderFirstPerson.h').read_text()
source = (root / 'camera/RiderFirstPerson.cpp').read_text()
camera = (root / 'drivables/DriveCamera.cpp').read_text()


def block(text, signature):
    start = text.index(signature)
    end = text.index('{', start) + 1
    depth = 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>
using UInt8=unsigned char;
void Log(const char*,...){}
struct NiVector3 {float x=0,y=0,z=0;};
struct NiAVObject {
 struct Transform {float scale=1;NiVector3 translate;} m_transformLocal,m_transformWorld;
 unsigned refs=1,updates=0;
};
using NiNode=NiAVObject;
NiNode body,head,replacement,otherRoot;
struct AnimData {NiNode* nSceneRoot=&body;NiNode* nHead=&head;} anim,firstAnim;
struct BaseProcess {AnimData* data=&anim;AnimData* GetAnimData(){return data;}} process;
struct PlayerCharacter {
 NiNode* root=&body;
 BaseProcess* baseProcess=&process;
 AnimData* animData1stPerson=&firstAnim;
 NiVector3 rotation;
 bool third=false,dead=false;
 bool IsThirdPerson(){return third;}
 bool GetDead(){return dead;}
 NiNode* GetRefNiNode(){return root;}
 static PlayerCharacter* GetSingleton();
} pc;
PlayerCharacter* livePlayer=&pc;
PlayerCharacter* PlayerCharacter::GetSingleton(){return livePlayer;}
using Actor=PlayerCharacter;
unsigned retains=0,releases=0;
void NiReplaceObject(void* slot,NiAVObject* next){
 auto& old=*static_cast<NiAVObject**>(slot);
 if(old==next)return;
 if(old){assert(old->refs);--old->refs;++releases;}
 old=next;
 if(next){assert(next->refs);++next->refs;++retains;}
}
namespace Drivables {void UpdateSceneObject(UInt8* raw){
 auto node=reinterpret_cast<NiAVObject*>(raw);
 assert(node->refs);++node->updates;
 node->m_transformWorld.scale=node->m_transformLocal.scale;
}}
using UInt32=unsigned;
struct Config {bool livingMount=false,riderViewModel=true,bicycle=true,motorcycle=false,standingRider=false;} s_cfg;
struct Bank {struct {bool phase=false;} transition;bool driving=true;UInt32 vehRefID=0;} s_playerSession;
auto s_cur=&s_playerSession;
bool s_driving=true,s_aiDriving=false,s_mountPhase=false;
struct {bool active=false;} s_cameraTransition;
struct InterfaceManager {
 unsigned currentMode=1;bool pipBoyMode=false;
 static InterfaceManager* GetSingleton(){static InterfaceManager ui;return &ui;}
};
struct VATSCameraData {bool mode=false;static VATSCameraData* Get(){static VATSCameraData vats;return &vats;}};
namespace ThermalView {bool active=false;bool Active(){return active;}}
namespace MissileCamera {bool active=false;bool Active(){return active;}}
namespace BeamStation {bool CameraActive(){return false;}}
namespace SightView {enum class Mode{None,Periscope,Gunner};Mode next=Mode::None;bool eligible=false;
 template<class... A> Mode Update(bool e,A&&...){eligible=e;return e?next:Mode::None;}}
namespace RideControls {enum class Action{Aim};bool Held(Action){return false;}}
struct TimeGlobal {
 float secondsPassed = 1.0f / 60.0f;
 static TimeGlobal* Get(){static TimeGlobal clock; return &clock;}
};
namespace WorldClock {bool held=false; bool Held(){return held;}}
namespace CowboyLasso {unsigned applications=0; void ApplyPoseAndVisuals(PlayerCharacter*){++applications;}}
namespace SeatedPoseTrace {void Update(PlayerCharacter*,bool){}}
struct TESObjectREFR;
TESObjectREFR* ResolveVehicleRef(){return nullptr;}
UInt8* GetVehicleNode(TESObjectREFR*){return nullptr;}
#define __cdecl
constexpr unsigned long kAddr_GetObjectByName=0;
NiVector3 WorldDeltaToLocal(NiAVObject*,const NiVector3& delta){return delta;}
float s_heading=0;
namespace CycleAnim {bool FreeBody(){return false;}bool Active(){return false;}}
bool s_bicycleRiderWorldValid=true,s_seatedRiderActive=false,poseReady=true;
unsigned poses=0,pedals=0,grips=0,ambient=0,guns=0,feet=0;
NiVector3 nextHead{20,30,40};
bool ApplyBicycleRiderVisual(PlayerCharacter* player){
 if(!player||!poseReady)return false;
 ++poses;head.m_transformWorld.translate=nextHead;
 head.m_transformWorld.scale=head.m_transformLocal.scale;return true;
}
bool ApplySeatedRiderVisual(PlayerCharacter* player){return ApplyBicycleRiderVisual(player);}
bool SeatedRiderPoseReady(){return poseReady;}
Actor* CurrentDriverActor(){return &pc;}
void ApplyBicyclePedalPose(PlayerCharacter*){++pedals;}
void NoteMotorcycleDabSkipped(const char*){}
void ApplyBicycleGripPose(PlayerCharacter*){++grips;}
void ApplyRiderAmbientMotion(PlayerCharacter*){++ambient;head.m_transformWorld.translate.z+=2;}
void ApplyDriverFootrestPose(PlayerCharacter*){++feet;}
namespace HorseGunPose {bool OwnsRightArm(){return true;}void Apply(PlayerCharacter*){++guns;}}
NiNode cameraNodeStorage;
bool HorseCameraLocalPosition(NiAVObject*,const NiVector3& world,NiVector3& local){local=world;return true;}
namespace DrivingCameraHandoff {void Capture(NiAVObject*,PlayerCharacter*,unsigned,unsigned,bool){assert(false);}}
unsigned DrivablesFrame(){return 1;}
'''

prepare = camera[camera.index('\t\tbool bicycleBodyPrepared ='):camera.index('\t\tPlayerCharacter* horsePC =')]
post = camera[camera.index('\t\tbool bicycleVisualApplied = bicycleBodyPrepared'):camera.index('\t\tif (logCamera && bicyclePC)', camera.index('\t\tbool bicycleVisualApplied = bicycleBodyPrepared'))]
step = r'''
void Step(bool mountedDialogue=false){
 void* cameraNode=&cameraNodeStorage;
 PlayerCharacter* bicyclePC=s_cfg.bicycle?&pc:nullptr;
 bool bicycleThirdPerson=pc.third,bicycleCameraPrepared=true;
'''+prepare+post+r'''
}
'''
finish_start = camera.index('\t\tint result = s_originalCameraUpdate(cameraNode, updateData);', camera.index('\t\tbool bicycleBodyPrepared ='))
finish_guard = camera[finish_start:camera.index('\t\tif (horseHeadCamera) {', finish_start)]
lifetime = r'''
namespace RideContinuation {
 struct Token {Actor* actor;};
 bool current=true;
 bool Current(const Token&){return current;}
}
unsigned mutation=0,afterOriginal=0,originalCalls=0;
int s_originalCameraUpdate(void*,void*){
 ++originalCalls;
 if(mutation==1){
  RiderFirstPerson::Reset();anim.nHead=&replacement;RiderFirstPerson::Apply(&pc,true);
  RideContinuation::current=false;
 }
 if(mutation==2){pc.root=&otherRoot;anim.nSceneRoot=&otherRoot;}
 if(mutation==3)livePlayer=nullptr;
 return 73;
}
int Finish(){
 bool nativeCamera=false,bicycleHandoff=false,ordinaryCamera=false,horseStepDown=false;
 void* cameraNode=nullptr;void* updateData=nullptr;
 RideContinuation::Token continuation{livePlayer};
 bool riderHeadCamera=true;
 NiNode* cameraRiderRoot=pc.GetRefNiNode();
'''+finish_guard+r'''
 ++afterOriginal;return result;
}
'''

tests = r'''
using Drivables::RiderFirstPerson::CameraPosition;
bool Close(float a,float b){return std::fabs(a-b)<.0001f;}
void Reset(){
 RiderFirstPerson::Reset();assert(retains==releases);
 body={};head={};replacement={};otherRoot={};pc={};process={};anim={};firstAnim={};
 retains=releases=poses=pedals=grips=ambient=guns=feet=0;
 livePlayer=&pc;RideContinuation::current=true;mutation=afterOriginal=originalCalls=0;
 s_cfg={};s_driving=true;s_aiDriving=s_mountPhase=false;s_cameraTransition={};s_cur=&s_playerSession;
 s_playerSession={};*InterfaceManager::GetSingleton()={};*VATSCameraData::Get()={};
 ThermalView::active=MissileCamera::active=false;
 s_bicycleRiderWorldValid=poseReady=true;s_seatedRiderActive=false;cameraNodeStorage={};nextHead={20,30,40};
 SightView::next=SightView::Mode::None;SightView::eligible=false;
}
int main(){
 Reset();WorldClock::held=true;Step();assert(!CowboyLasso::applications);
 WorldClock::held=false;TimeGlobal::Get()->secondsPassed=0;Step();assert(!CowboyLasso::applications);
 TimeGlobal::Get()->secondsPassed=1.0f/60.0f;
 Reset();Step();assert(CowboyLasso::applications==1);assert(poses==1&&pedals==1&&grips==1&&ambient==1&&guns==1);
 auto eye=cameraNodeStorage.m_transformLocal.translate;
 assert(Close(eye.x,20)&&Close(eye.y,44)&&Close(eye.z,48));
 assert(head.refs==2&&Close(head.m_transformWorld.scale,.001f));
 for(unsigned i=0;i<100;++i){nextHead.z+=1;Step();}
 assert(poses==101&&retains==1&&releases==0);
 assert(Close(cameraNodeStorage.m_transformLocal.translate.z,nextHead.z+8));
 pc.third=true;Step();assert(head.refs==1&&Close(head.m_transformLocal.scale,1));
 //a paused or selectively updated skeleton must publish the head restore immediately
 Reset();s_cfg.bicycle=false;s_seatedRiderActive=true;head.m_transformLocal.scale=.8f;
 for(unsigned i=0;i<100;++i){
  pc.third=false;RiderFirstPerson::Apply(&pc,true);
  assert(Close(head.m_transformWorld.scale,.001f)&&head.refs==2);
  pc.third=true;RiderFirstPerson::Apply(&pc,false);
  assert(Close(head.m_transformLocal.scale,.8f)&&Close(head.m_transformWorld.scale,.8f)&&head.refs==1);
 }
 NiVector3 thirdEye;assert(!CameraPosition(&pc,thirdEye));
 Reset();RiderFirstPerson::Apply(&pc,true);RiderFirstPerson::Apply(&pc,false);
 assert(Close(head.m_transformWorld.scale,1)&&head.refs==1);
 Reset();RiderFirstPerson::Apply(&pc,true);RiderFirstPerson::Reset();
 assert(Close(head.m_transformWorld.scale,1)&&head.refs==1);
 Reset();RiderFirstPerson::Apply(&pc,true);pc.root=&otherRoot;
 unsigned retiredUpdates=head.updates;RiderFirstPerson::Reset();
 assert(head.updates==retiredUpdates&&head.refs==1&&Close(head.m_transformLocal.scale,1));
 Reset();s_cfg.bicycle=false;s_seatedRiderActive=true;Step();
 assert(poses==1&&feet==1&&guns==1&&head.refs==2);
 assert(Close(cameraNodeStorage.m_transformLocal.translate.z,46));
 //a seated ride without a rider viewmodel still takes its eye from the posed head
 Reset();s_cfg.bicycle=false;s_cfg.riderViewModel=false;s_seatedRiderActive=true;Step();
 assert(head.refs==2&&Close(cameraNodeStorage.m_transformLocal.translate.z,46));
 //an authored periscope owns first person, the head eye and the rider pose stay off
 Reset();s_cfg.bicycle=false;s_seatedRiderActive=true;SightView::next=SightView::Mode::Periscope;Step();
 assert(SightView::eligible&&poses==0&&feet==0&&head.refs==1&&Close(cameraNodeStorage.m_transformLocal.translate.z,0));
 Reset();s_cfg.bicycle=false;s_seatedRiderActive=true;pc.third=true;SightView::next=SightView::Mode::Periscope;Step();
 assert(!SightView::eligible);
 for(bool cycle:{false,true}){
  Reset();s_cfg.bicycle=cycle;s_seatedRiderActive=!cycle;Step();assert(RiderFirstPerson::Hidden());
  cameraNodeStorage.m_transformLocal.translate.z=125;
  SightView::next=SightView::Mode::Periscope;Step(true);
  assert(!SightView::eligible&&!RiderFirstPerson::Hidden()&&Close(cameraNodeStorage.m_transformLocal.translate.z,125));
  SightView::next=SightView::Mode::None;Step();assert(RiderFirstPerson::Hidden());
 }
 Reset();head.m_transformLocal.scale=.8f;Step();
 unsigned oldUpdates=head.updates;anim.nHead=&replacement;Step();assert(head.updates==oldUpdates);
 assert(head.refs==1&&Close(head.m_transformLocal.scale,.8f)&&replacement.refs==2);
 head.m_transformLocal.scale=.6f;replacement.m_transformLocal.scale=.7f;
 RiderFirstPerson::Reset();assert(Close(replacement.m_transformLocal.scale,.7f));
 assert(retains==releases);
 Reset();Step();head.m_transformLocal.scale=.9f;Step();RiderFirstPerson::Reset();
 assert(Close(head.m_transformLocal.scale,.9f));
 Reset();Step();pc.root=&otherRoot;Step();assert(head.refs==1&&Close(head.m_transformLocal.scale,1));
 NiVector3 out{7,8,9};assert(!CameraPosition(&pc,out)&&out.x==7);
 Reset();process.data=&firstAnim;assert(!CameraPosition(&pc,out));
 Reset();pc.baseProcess=nullptr;assert(!CameraPosition(&pc,out));
 Reset();anim.nHead=nullptr;assert(!CameraPosition(&pc,out));
 Reset();body.m_transformWorld.scale=0;assert(!CameraPosition(&pc,out));
 Reset();pc.rotation.z=std::numeric_limits<float>::quiet_NaN();assert(!CameraPosition(&pc,out));
 Reset();head.m_transformWorld.translate.x=std::numeric_limits<float>::infinity();assert(!CameraPosition(&pc,out));
 Reset();body.m_transformWorld.scale=2;pc.rotation.z=1.57079632679f;
 assert(CameraPosition(&pc,out)&&Close(out.x,28)&&Close(out.y,0)&&Close(out.z,12));
 for(unsigned gate=0;gate<10;++gate){
  Reset();Step();
  switch(gate){
   case 0:pc.third=true;break;case 1:s_driving=false;break;
   case 2:s_playerSession.transition.phase=true;break;case 3:s_mountPhase=true;break;
   case 4:s_cameraTransition.active=true;break;case 5:InterfaceManager::GetSingleton()->pipBoyMode=true;break;
   case 6:VATSCameraData::Get()->mode=true;break;case 7:ThermalView::active=true;break;
   case 8:MissileCamera::active=true;break;case 9:s_cfg.riderViewModel=false;break;
  }
  Step();assert(head.refs==1&&Close(head.m_transformLocal.scale,1));
 }
 Reset();Step();RiderFirstPerson::Reset();RiderFirstPerson::Reset();assert(retains==releases);
 Reset();Step();assert(Finish()==73&&afterOriginal==1&&originalCalls==1);
 Reset();Step();mutation=1;assert(Finish()==73&&afterOriginal==0&&originalCalls==1);
 assert(replacement.refs==2&&Close(replacement.m_transformLocal.scale,.001f));
 Reset();Step();mutation=2;assert(Finish()==73&&afterOriginal==0&&head.refs==1);
 Reset();Step();mutation=3;assert(Finish()==73&&afterOriginal==0);
 //a camera update that reached the final site keeps the hide, one that ended early shows the head
 Reset();Step();assert(RiderFirstPerson::Hidden());
 UInt32 calls=s_cameraFinalCalls;++s_cameraFinalCalls;LapseRiderHead(&pc,calls);
 assert(RiderFirstPerson::Hidden()&&Close(head.m_transformLocal.scale,.001f));
 PlayerCharacter other;calls=s_cameraFinalCalls;LapseRiderHead(&other,calls);
 assert(RiderFirstPerson::Hidden());
 LapseRiderHead(&pc,calls);
 assert(!RiderFirstPerson::Hidden()&&Close(head.m_transformLocal.scale,1)&&head.refs==1);
 LapseRiderHead(&pc,calls);assert(Close(head.m_transformLocal.scale,1));
 Reset();
 puts("rider first person: current posed eyes, one pose per pass, head ownership/restoration, root replacement, camera gates and the early-ended camera update passed");
}
'''
shared_header = header[header.index('namespace Drivables::RiderFirstPerson'):]
shared_source = source[source.index('namespace Drivables::RiderFirstPerson'):]
production = shared_header + shared_source + '\nusing namespace Drivables;\n'
production += block(camera,'static bool PrepareBicycleBody(') + block(camera,'static bool RiderHeadView(')
production += 'static UInt32 s_cameraFinalCalls = 0;\n' + block(camera,'static void LapseRiderHead(')
wrapper = block(camera,'static void __fastcall PlayerCameraUpdateHook(')
assert wrapper.count('original(pc, arg1, arg2);') == 2 and wrapper.count('LapseRiderHead(pc, finalCalls);') == 2
assert wrapper.index('UInt32 finalCalls = s_cameraFinalCalls;') < wrapper.index('original(pc, arg1, arg2);')
final = block(camera,'int __fastcall CameraUpdateHook(')
assert final.index('++s_cameraFinalCalls;') < final.index('static bool busy')
with TemporaryDirectory(prefix='rider-first-person-') as tmp:
    cpp, exe = Path(tmp)/'body.cpp',Path(tmp)/'body'
    cpp.write_text(fixture + production + step + lifetime + tests)
    for flags in (['-O2'],['-O1','-fsanitize=address,undefined','-fno-omit-frame-pointer']):
        subprocess.run(['g++','-std=c++17',*flags,str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
