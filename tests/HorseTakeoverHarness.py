"""Execute horse takeover production orchestration with callback-capable engine boundaries."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/HorseTakeover.cpp').read_text()
source = source[source.index('namespace Drivables::HorseTakeover {'):]
fixture = r'''#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include "drivables/HorseTakeover.h"
using UInt32=unsigned;
struct NiVector3 { float x=0,y=0,z=0; };
struct NiNode {};
struct AnimData { NiNode* nBip01=nullptr; };
struct BaseProcess { unsigned processLevel=0; void PushActorAway(struct Actor*,float,float,float,float); };
struct TESForm { unsigned refID=0; bool actor=false; bool IsActor(){return actor;} };
struct TESObjectREFR : TESForm {
 TESForm* baseForm=nullptr; TESForm* owner=nullptr; NiVector3 position;
 TESForm* GetOwner(){return owner;} bool IsOwnedByActor(struct Actor*,bool);
};
struct Actor : TESObjectREFR {
 BaseProcess* baseProcess=nullptr; AnimData* animation=nullptr; NiNode* root=nullptr;
 bool dead=false,deleted=false,disabled=false,knocked=false; void* parentCell=(void*)1;
 bool IsDeleted(){return deleted;} bool GetDisabled(){return disabled;} bool GetDead(){return dead;}
 bool GetHasKnockedState(){return knocked;} AnimData* GetAnimData(){return animation;}
 NiNode* GetRefNiNode(){return root;} float AdjustPushForce(float f){return f;}
};
struct PlayerCharacter : Actor {static PlayerCharacter* GetSingleton();};
namespace hkpCharacterState {enum {kState_OnGround,kState_InAir};}
struct bhkCharacterController {struct {unsigned hkState=hkpCharacterState::kState_OnGround;} chrContext;} controller;
struct InterfaceManager {unsigned currentMode=1;bool pipBoyMode=false;static InterfaceManager* GetSingleton();} ui;
struct MessageMenu {static void* Get(){return nullptr;}};
namespace Drivables {
constexpr unsigned kMaxAiSessions=8,kRide_Companion=4,kRide_Race=3,kRide_Traveller=5,LAYER_CAMERAPICK=35;
unsigned world=1,generation=1;bool permit=false,wet=false,known=false,claimed=false,clear=true,groundPoint=true,poseValid=true,releaseValid=true,pushAllowed=true;
unsigned pushes=0,attacks=0,stops=0,mounts=0,restores=0,placements=0,parkClears=0;unsigned playerRide=0;
std::function<void(const char*)> callback;
void Callback(const char* at){if(callback)callback(at);}
TESForm horseBase,brahminBase,foreignBase,owner,otherOwner;Actor horse,rider,replacement;PlayerCharacter player;NiNode node,skeleton,newSkeleton;AnimData anim;BaseProcess process,otherProcess;
struct Config {bool livingMount=true;};
struct Npc {Actor* value=nullptr;unsigned RefID()const{return value?value->refID:0;}Actor* Resolve()const{return value;}};
struct VehicleSessionState {bool driving=false;unsigned vehRefID=0;Config cfg;unsigned rideSource=kRide_Traveller;bool aiMountRight=false;Npc aiNpc;struct Transition {unsigned phase=0,vehicleID=0;} transition;};
VehicleSessionState s_aiSessions[kMaxAiSessions],s_playerSession;VehicleSessionState* s_cur=&s_playerSession;
struct BankScope {VehicleSessionState* prev;BankScope(VehicleSessionState* b):prev(s_cur){s_cur=b;}~BankScope(){s_cur=prev;}};
TESForm* LookupForm(unsigned id){if(id==horse.refID)return &horse;if(id==rider.refID)return &rider;return nullptr;}
unsigned SpawnedActorWorld(){return world;}
namespace RideContinuation {struct Token {unsigned generation;};Token Capture(){return {Drivables::generation};}}
bool IsLivingMountActor(TESObjectREFR* ref){
 return ref && ref->IsActor() && (ref->baseForm==&horseBase || ref->baseForm==&brahminBase);
}
namespace HorseAppearance {bool IsBase(unsigned id){return id==horseBase.refID;}}
namespace HorseOwnership {unsigned StolenFrom(unsigned){return known?owner.refID:0;}}
namespace HorseMount {
 bool active=true,climbing=false,stepping=false;
 bool AiActive(unsigned){return active;}bool AiMountClipActive(unsigned){return climbing;}bool AiDismountClipActive(unsigned){return stepping;}
 bool AiSeatWorld(unsigned,NiVector3& out){out={0,0,100};return poseValid;}
 bool MountGroundPoint(Actor*,const Config&,bool right,NiVector3& out,float& yaw){out={right?100.0f:-100.0f,0,0};yaw=0;Callback("point");return groundPoint;}
}
namespace BicycleFall {struct Pose {NiNode* root=nullptr;struct {NiVector3 translate;} world;};
 bool CapturePose(Actor* r,NiNode* root,Pose& p){p.root=root;p.world.translate={0,0,100};return poseValid;}
 bool Restore(Actor*,const Pose&){++restores;Callback("pose");return poseValid;}}
namespace AiRideEnd {struct Claimant {bool sameSpace=true;float distance=100;} claimant;
 Claimant ReadClaimant(unsigned){return claimant;}bool HandoverFires(Claimant c){return c.sameSpace;}
 bool HandoverStepOffRight(Actor*,const Config&,bool){return true;}
 float StandHeight(Actor*,Actor*,float,float,float z){Callback("ground");return z+5;}}
namespace Racing {bool allowed=true;bool MayUse(unsigned,unsigned){return allowed;}}
namespace MountedTravellers {void ClaimHorse(unsigned){claimed=true;Callback("claim");}}
namespace RiderBrain {void ForgetVehicle(unsigned){++parkClears;}}
namespace RideNavigationAccess {int RayContext(){return 0;}}
namespace SceneQueries {
 struct RayRequest {NiVector3 from,to;unsigned filter;bool skip;unsigned horse,rider;};
 struct RayOutputs {float* fraction;unsigned* actor;TESObjectREFR** owner;int* material;void** body;NiVector3* normal;bool* complete;};
 bool ProbeRay(int,RayRequest q,RayOutputs o){assert(q.horse==horse.refID&&q.rider==rider.refID);*o.complete=true;Callback("ray");return !clear;}}
namespace RideTransition {bool Requested(const VehicleSessionState::Transition& t,unsigned id){return t.phase&&t.vehicleID==id;}}
unsigned VehicleFilterInfo(Actor*,unsigned){return 0;}
bool ActorInWater(Actor*){return wet;}void* GetCharCtrl(Actor*){return &controller;}
unsigned GetPlayerVehicle(){return playerRide;}
void TeleportActor(Actor* a,const NiVector3& p){++placements;a->position=p;Callback("place");}
bool BeginHorseCommandMount(unsigned id){++mounts;s_playerSession.transition={1,id};Callback("mount");return true;}
void Log(const char*,...){}
namespace HorseTakeoverAccess {bool Release(unsigned slot,uint32_t h,uint32_t r){
 ++stops;++generation;Callback("release");if(!releaseValid)return false;
 if(!HorseTakeover::Releasing(h,r))return false;
 NiVector3 p;if(!HorseTakeover::ReleasePosition(&rider,p))return false;
 assert(p.z==100);TeleportActor(&rider,p);
 s_aiSessions[slot].driving=false;s_aiSessions[slot].vehRefID=0;
 HorseTakeover::Released(h,r);return true;}}
}
PlayerCharacter* PlayerCharacter::GetSingleton(){return &Drivables::player;}
InterfaceManager* InterfaceManager::GetSingleton(){return &ui;}
bool TESObjectREFR::IsOwnedByActor(Actor*,bool){return Drivables::permit;}
void BaseProcess::PushActorAway(Actor* r,float x,float y,float z,float force){using namespace Drivables;++pushes;assert(force==4&&z==r->position.z);assert(x<r->position.x);r->knocked=pushAllowed;Callback("push");}
template<class R,class... A> R ThisCall(unsigned address,Actor*,A...){assert(address==0x8987F0);++Drivables::attacks;Drivables::Callback("attack");}
'''
tests = r'''
using namespace Drivables;
void ResetFixture(){
 callback={};HorseTakeover::Reset();world=generation=1;
 permit=wet=known=claimed=false;clear=groundPoint=poseValid=releaseValid=pushAllowed=true;
 pushes=attacks=stops=mounts=restores=placements=parkClears=playerRide=0;
 horseBase={10,false};foreignBase={11,false};owner={20,false};otherOwner={21,false};
 horse=Actor();horse.actor=true;horse.refID=100;horse.baseForm=&horseBase;horse.owner=&owner;
 rider=Actor();rider.actor=true;rider.refID=200;rider.baseForm=&foreignBase;rider.baseProcess=&process;rider.animation=&anim;rider.root=&node;anim.nBip01=&skeleton;
 player=PlayerCharacter();player.actor=true;player.refID=0x14;
 for(auto& b:s_aiSessions)b={};s_playerSession={};s_cur=&s_playerSession;
 s_aiSessions[0].driving=true;s_aiSessions[0].vehRefID=horse.refID;s_aiSessions[0].aiNpc.value=&rider;
 HorseMount::active=true;HorseMount::climbing=HorseMount::stepping=false;
 AiRideEnd::claimant={};controller.chrContext.hkState=hkpCharacterState::kState_OnGround;Racing::allowed=true;
}
void Queue(){auto a=HorseTakeover::CaptureApproval(&horse);assert(HorseTakeover::Authorize(a));assert(HorseTakeover::Request(&horse,0));assert(HorseTakeover::Waiting(horse.refID));}
int main(){
 ResetFixture();Queue();HorseTakeover::Update();assert(pushes==1&&attacks==1&&stops==1&&mounts==1&&restores==1&&claimed&&rider.knocked);
 assert(HorseTakeover::Reserved(horse.refID));HorseTakeover::Update();assert(pushes==1&&mounts==1);
 playerRide=horse.refID;HorseTakeover::Update();assert(!HorseTakeover::Reserved(horse.refID));
 ResetFixture();known=true;assert(HorseTakeover::Request(&horse,0));HorseTakeover::Update();assert(pushes==1);
 ResetFixture();assert(HorseTakeover::Request(&horse,0));HorseTakeover::Update();assert(!stops&&!pushes&&!HorseTakeover::Reserved(horse.refID));
 for(int which=0;which<5;++which){ResetFixture();auto a=HorseTakeover::CaptureApproval(&horse);
  if(which==0)horse.owner=&otherOwner;if(which==1)++world;if(which==2)++generation;if(which==3)s_aiSessions[0].aiNpc.value=nullptr;if(which==4)horse.baseForm=&foreignBase;
  assert(!HorseTakeover::Authorize(a));}
 ResetFixture();horse.baseForm=&foreignBase;assert(!HorseTakeover::Request(&horse,0));
 assert(!HorseTakeover::CaptureApproval(&horse).horse);
 ResetFixture();brahminBase={12,false};horse.baseForm=&brahminBase;
 assert(!HorseTakeover::Request(&horse,0));
 s_aiSessions[0].driving=false;
 auto approval=HorseTakeover::CaptureApproval(&horse);
 assert(approval.horse==horse.refID && !approval.rider && HorseTakeover::Authorize(approval));
 horse.owner=&otherOwner;assert(!HorseTakeover::Authorize(approval));
 ResetFixture();permit=true;assert(!HorseTakeover::Request(&horse,0));
 for(unsigned source:{kRide_Companion,kRide_Race}){ResetFixture();known=true;s_aiSessions[0].rideSource=source;assert(HorseTakeover::Request(&horse,0));HorseTakeover::Update();assert(!stops&&!pushes);}
 for(int which=0;which<12;++which){ResetFixture();Queue();
  switch(which){case 0:AiRideEnd::claimant.distance=221;break;case 1:AiRideEnd::claimant.sameSpace=false;break;case 2:HorseMount::climbing=true;break;case 3:HorseMount::stepping=true;break;case 4:rider.dead=true;break;case 5:rider.knocked=true;break;case 6:controller.chrContext.hkState=hkpCharacterState::kState_InAir;break;case 7:wet=true;break;case 8:poseValid=false;break;case 9:clear=false;break;case 10:s_playerSession.transition.phase=1;break;case 11:++world;break;}
  HorseTakeover::Update();assert(!stops&&!pushes&&!attacks&&!mounts&&!claimed&&!HorseTakeover::Reserved(horse.refID));}
 ResetFixture();Queue();pushAllowed=false;HorseTakeover::Update();assert(pushes==1&&mounts==1&&placements==2&&!rider.knocked);
 ResetFixture();Queue();releaseValid=false;HorseTakeover::Update();assert(stops==1&&!pushes&&!attacks&&!mounts&&!claimed);
 for(const char* phase:{"point","ray","ground","release","claim","attack","pose","push","mount"}){
  ResetFixture();Queue();bool called=false;callback=[&](const char* at){if(!called&&std::string(at)==phase){called=true;HorseTakeover::Update();}};
  HorseTakeover::Update();assert(called&&pushes==1&&attacks==1&&mounts==1);
 }
 for(const char* phase:{"ray","release","claim","attack","pose","push"}){
  ResetFixture();Queue();callback=[&](const char* at){if(std::string(at)==phase)HorseTakeover::Reset();};
  HorseTakeover::Update();assert(mounts==0&&!HorseTakeover::Reserved(horse.refID));
 }
 for(int which=0;which<8;++which){ResetFixture();Queue();callback=[&](const char* at){if(std::string(at)!="attack")return;
  if(which==0)rider.baseProcess=&otherProcess;if(which==1)anim.nBip01=&newSkeleton;if(which==2)rider.dead=true;if(which==3)++world;if(which==4)++generation;if(which==5)player.dead=true;if(which==6)horse.owner=&otherOwner;if(which==7)permit=true;};
  HorseTakeover::Update();assert(attacks==1&&!pushes&&!mounts&&!HorseTakeover::Reserved(horse.refID));}
 for(int which=0;which<5;++which){ResetFixture();Queue();callback=[&](const char* at){if(std::string(at)!="ray")return;
  if(which==0)horse.owner=&otherOwner;if(which==1)s_aiSessions[0].aiNpc.value=&replacement;if(which==2)player.dead=true;if(which==3)s_aiSessions[0].rideSource=kRide_Race;if(which==4)Racing::allowed=false;};
  HorseTakeover::Update();assert(!stops&&!attacks&&!pushes&&!mounts&&!HorseTakeover::Reserved(horse.refID));}
 puts("PASS horse-only takeover: approvals, pose ordering, reservation, native veto, cancellation and callback invalidation");
}
'''
with TemporaryDirectory(prefix='horse-takeover-') as directory:
    path=Path(directory)/'test.cpp'
    path.write_text('#include <string>\n'+fixture+'\n'+source+'\n'+tests)
    for name,flags in [('release',['-O2']),('sanitised',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer'])]:
        binary=Path(directory)/name
        subprocess.run(['g++','-std=c++17','-I',str(root),*flags,str(path),'-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True)
