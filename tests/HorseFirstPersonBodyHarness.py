"""exercise production mounted-body visibility against the native node contract."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/HorseMount.cpp").read_text()
start = source.index("\tusing Drivables::RiderFirstPerson::FirstPersonBone")
end = source.index("\n\tstatic bool CanRequest", start)
header = (root / "camera/RiderFirstPerson.h").read_text()
shared = (root / "camera/RiderFirstPerson.cpp").read_text()
mask = shared[shared.index("\tstatic FirstPersonBone* s_owners"):shared.index("\n\tbool EyePosition")]
state = header[header.index("\tstruct FirstPersonBone"):header.index("\tvoid SetFirstPersonBone")]
production = "namespace Drivables::RiderFirstPerson {\n" + state + mask + "}\n" + source[start:end]
production += "\nusing Drivables::RiderFirstPerson::kFirstPersonHiddenScale;\n"
production += source[source.index("\tbool ApplyVisual(PlayerCharacter* pc)"):source.index("\n\tbool FacingYaw(")]

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#define __cdecl
using SInt32 = int;
using UInt8 = unsigned char;
struct NiFixedString {
 const char* name;
 static NiFixedString Intern(const char* name){return {name};}
};
struct NiUpdateData {bool updateControllers=false;};
struct NiAVObject {
 struct {float scale=1;} m_transformLocal;
 bool hidden=false;
 unsigned refs=1,updates=0;
 void SetHidden(bool value){hidden=value;}
 NiAVObject* GetObjectByName(NiFixedString*);
 void UpdateTransformAndBounds(const NiUpdateData&);
};
using NiNode=NiAVObject;
NiNode body,firstPerson,head,leftArm,rightArm,newHead,newLeft,newRight,part;
NiNode skin,replacement;
NiNode* skinned=&skin;
float headZ=0,faceBoundZ=0;
NiAVObject* currentLeft=&leftArm;
NiAVObject* currentRight=&rightArm;
struct AnimData {NiNode* nHead=&head;} anim;
struct BaseProcess {
 bool out=false,wants=false;
 bool IsWeaponOut(){return out;}
 bool GetWantsWeaponOut(){return wants;}
} process;
struct BipedAnim {struct {NiAVObject* object=nullptr;} slotData[20];} biped;
struct Actor {
 NiNode* body=&::body;
 NiNode* GetRefNiNode(){return body;}
};
struct DialogMenu {static inline bool open=false;static bool Get(){return open;}};
struct PlayerCharacter : Actor {
 bool third=true,byte64C=false;
 BaseProcess* baseProcess=&process;
 NiNode* node1stPerson=&firstPerson;
 BipedAnim* bipedAnims=&biped;
 bool IsThirdPerson(){return third;}
} pc;
struct Rider {
 bool player=true,active=true,mountArmed=false;
 float mountHold=0,mountStall=0;
 unsigned mountClip=0;
 int lastPOV=-1;
 const char* tag="test";
} rider;
struct {const char* name;} kEntries[]={{"mount"}};
constexpr float kMountSeconds=1.67f;
bool animAvailable=true;
AnimData* BodyAnimData(Rider&,Actor*){return animAvailable?&anim:nullptr;}
unsigned retains=0,releases=0;
void NiReplaceObject(void* slot,NiAVObject* next){
 auto& old=*static_cast<NiAVObject**>(slot);
 if(old==next)return;
 if(old){assert(old->refs);--old->refs;++releases;}
 old=next;
 if(next){assert(next->refs);++next->refs;++retains;}
}
NiAVObject* NiAVObject::GetObjectByName(NiFixedString* name){
 if(!std::strcmp(name->name,"BSFaceGenNiNodeSkinned"))return skinned;
 return !std::strcmp(name->name,"Bip01 L Clavicle")?currentLeft:currentRight;
}
void NiAVObject::UpdateTransformAndBounds(const NiUpdateData& data){
 assert(this==skinned&&!data.updateControllers);
 faceBoundZ=headZ;
 ++updates;
}
Rider& s_player=rider;
bool ApplyVisualRider(Rider& r,PlayerCharacter* player){
 if(!player||!r.active||!player->body)return false;
 headZ=156.3f;
 return true;
}
namespace Drivables {
 struct {bool active=false;unsigned mode=0;} s_cameraTransition;
 struct {struct {bool riderViewModel=true;} cfg;} bank;
 auto s_cur=&bank;
 void UpdateSceneObject(UInt8* object){
  auto node=reinterpret_cast<NiAVObject*>(object);assert(node->refs);++node->updates;
 }
}
void Log(const char*,...){}
'''

tests = r'''
void Reset(){
 ResetFirstPersonBones();
 DialogMenu::open=false;
 assert(retains==releases);
 body={};firstPerson={};head={};leftArm={};rightArm={};newHead={};newLeft={};newRight={};part={};
 pc={};rider={};process={};anim={};biped={};animAvailable=true;
 biped.slotData[2].object=&part;
 currentLeft=&leftArm;currentRight=&rightArm;
 Drivables::bank.cfg.riderViewModel=true;retains=releases=0;
 Drivables::s_cameraTransition={};
}
void Show(bool pose=true){SetVisibility(rider,&pc,pose);}
int main(){
 Reset();pc.byte64C=true;
 faceBoundZ=220.4f;
 assert(ApplyVisual(&pc)&&skin.updates==0);
 DialogMenu::open=true;headZ=220.4f;
 assert(ApplyVisual(&pc)&&skin.updates==1&&faceBoundZ==156.3f);
 pc.third=false;skinned=&replacement;faceBoundZ=headZ=220.4f;
 assert(ApplyVisual(&pc)&&replacement.updates==1&&skin.updates==1&&faceBoundZ==156.3f);
 pc.byte64C=false;
 assert(ApplyVisual(&pc)&&replacement.updates==1);
 pc.byte64C=true;rider.active=false;
 assert(!ApplyVisual(&pc)&&!ApplyVisual(nullptr)&&replacement.updates==1);
 rider.active=true;skinned=nullptr;
 assert(ApplyVisual(&pc));
 puts("PASS external mounted dialogue: skinned face follows final pose across POV and mesh changes");
 for(bool armed:{false,true}){
  Reset();pc.third=false;process.out=armed;head.m_transformLocal.scale=.8f;
  Show();assert(head.refs==2);
  DialogMenu::open=true;Show();
  assert(head.m_transformLocal.scale==kFirstPersonHiddenScale&&firstPerson.hidden!=armed);
  pc.byte64C=true;Show();
  assert(head.m_transformLocal.scale==.8f&&head.refs==1&&!body.hidden&&firstPerson.hidden);
  assert(leftArm.m_transformLocal.scale==1&&rightArm.m_transformLocal.scale==1&&retains==releases);
  unsigned captures=retains;
  for(int i=0;i<100;++i){pc.third=i%2;Show();}
  assert(retains==captures&&releases==captures&&head.m_transformLocal.scale==.8f);
  pc.third=false;DialogMenu::open=false;Show();
  assert(head.m_transformLocal.scale==kFirstPersonHiddenScale&&firstPerson.hidden!=armed);
  assert(leftArm.refs==(armed?2u:1u)&&rightArm.refs==leftArm.refs);
 }
 Reset();rider.mountHold=1.67f;
 SetVisibility(rider,&pc,false,true);
 assert(!body.hidden && firstPerson.hidden && rider.lastPOV==kEntryBodyView);
 SetVisibility(rider,&pc,true,false);
 assert(!body.hidden && rider.lastPOV==kThirdPersonView);
 SetVisibility(rider,&pc,false,false);
 assert(body.hidden && rider.lastPOV==kHiddenThirdPersonView);
 pc.third=false;SetVisibility(rider,&pc,false,true);
 assert(body.hidden && firstPerson.hidden);

 Reset();Show();assert(!body.hidden&&firstPerson.hidden&&head.m_transformLocal.scale==1);
 pc.third=false;part.hidden=true;Show();
 assert(!body.hidden&&firstPerson.hidden&&!part.hidden);
 assert(head.m_transformLocal.scale==kFirstPersonHiddenScale&&head.refs==2);
 assert(leftArm.m_transformLocal.scale==1&&rightArm.m_transformLocal.scale==1);
 process.wants=true;Show();
 assert(!body.hidden&&!firstPerson.hidden&&leftArm.m_transformLocal.scale==kFirstPersonHiddenScale);
 assert(rightArm.m_transformLocal.scale==kFirstPersonHiddenScale);
 unsigned held=retains;
 for(int i=0;i<100;++i)Show();
 assert(retains==held&&!releases);
 process.wants=false;process.out=true;Show();assert(!firstPerson.hidden);
 process.out=false;Show();assert(firstPerson.hidden&&leftArm.m_transformLocal.scale==1);
 assert(rightArm.m_transformLocal.scale==1&&leftArm.refs==1&&head.refs==2);
 pc.third=true;Show();assert(head.m_transformLocal.scale==1&&head.refs==1&&!body.hidden);
 assert(firstPerson.hidden&&retains==releases);
 Reset();head.m_transformLocal.scale=.8f;leftArm.m_transformLocal.scale=1.2f;
 pc.third=false;process.out=true;Show();
 head.m_transformLocal.scale=.9f;Show();pc.third=true;Show();
 assert(head.m_transformLocal.scale==.9f&&leftArm.m_transformLocal.scale==1.2f);
 Reset();pc.third=false;Show();head.m_transformLocal.scale=.7f;pc.third=true;Show();
 assert(head.m_transformLocal.scale==.7f);
 Reset();pc.third=false;process.out=true;Show();
 anim.nHead=&newHead;currentLeft=&newLeft;currentRight=&newRight;Show();
 assert(head.refs==1&&leftArm.refs==1&&rightArm.refs==1);
 assert(head.m_transformLocal.scale==1&&leftArm.m_transformLocal.scale==1);
 assert(newHead.refs==2&&newLeft.refs==2&&newRight.refs==2);
 Show(false);assert(body.hidden&&!firstPerson.hidden&&newHead.refs==1);
 assert(retains==releases);
 Reset();pc.third=false;Show();Drivables::bank.cfg.riderViewModel=false;Show();
 assert(body.hidden&&!firstPerson.hidden&&head.m_transformLocal.scale==1);
 Reset();pc.third=false;process.out=true;pc.node1stPerson=nullptr;Show();
 assert(!body.hidden&&leftArm.m_transformLocal.scale==1&&rightArm.m_transformLocal.scale==1);
 Reset();pc.third=false;Show();animAvailable=false;Show();
 assert(body.hidden&&!firstPerson.hidden&&head.refs==1);
 Reset();pc.third=false;process.out=true;Show();rider.active=false;Show();
 assert(body.hidden&&!firstPerson.hidden&&head.m_transformLocal.scale==1);
 assert(retains==releases);
 Reset();pc.third=false;Show();
 Rider npc;npc.player=false;Actor other;NiNode npcBody;other.body=&npcBody;
 SetVisibility(npc,&other,true);assert(!npcBody.hidden&&head.refs==2);
 SetVisibility(npc,&other,false);assert(npcBody.hidden&&head.refs==2);
 SetVisibility(rider,nullptr,false);ResetFirstPersonBones();
 assert(head.refs==1&&retains==releases);
 Reset();pc.third=false;rider.mountHold=1.4f;
 Show(false);assert(body.hidden&&firstPerson.hidden&&head.m_transformLocal.scale==1);
 //in first-person climb without an external transition, the eye sits inside the head so the head hides
 Show();assert(!body.hidden&&firstPerson.hidden&&head.m_transformLocal.scale==kFirstPersonHiddenScale);
 assert(rider.lastPOV==kMountingView);
 process.out=true;Show();assert(leftArm.m_transformLocal.scale==1&&rightArm.m_transformLocal.scale==1);
 Drivables::s_cameraTransition={true,1};rider.mountHold=0;Show();
 assert(rider.lastPOV==kMountingView&&head.m_transformLocal.scale==1);
 Drivables::s_cameraTransition.active=false;Show();
 assert(rider.lastPOV==kMountedWeaponView&&head.m_transformLocal.scale==kFirstPersonHiddenScale);
 rider.mountHold=1;Show();
 assert(head.m_transformLocal.scale==kFirstPersonHiddenScale&&leftArm.m_transformLocal.scale==1);
 pc.third=true;Show();assert(!body.hidden&&head.m_transformLocal.scale==1&&retains==releases);
 Reset();pc.third=false;Drivables::bank.cfg.riderViewModel=false;
 rider.mountArmed=true;Show();assert(!body.hidden&&firstPerson.hidden&&head.m_transformLocal.scale==kFirstPersonHiddenScale);
 rider.mountArmed=false;Show();assert(body.hidden&&!firstPerson.hidden);
 Reset();pc.third=false;Drivables::s_cameraTransition={true,2};Show();
 assert(rider.lastPOV==kMountedBodyView&&head.m_transformLocal.scale==kFirstPersonHiddenScale);
 Reset();pc.third=false;process.out=true;Show();
 --head.refs;--leftArm.refs;--rightArm.refs;
 assert(head.refs==1);ResetFirstPersonBones();
 assert(head.refs==0&&leftArm.refs==0&&rightArm.refs==0&&retains==releases);
 puts("horse first-person body: complete mount presentation, visibility, arm handoff, scale restoration, 3D replacement and ownership passed");
}
'''

with TemporaryDirectory(prefix="horse-first-person-") as tmp:
    cpp, exe = Path(tmp) / "body.cpp", Path(tmp) / "body"
    cpp.write_text(fixture + production + tests)
    subprocess.run(["g++", "-std=c++17", "-O1", "-fsanitize=undefined",
                    str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
