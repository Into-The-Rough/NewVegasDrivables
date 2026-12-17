"""Exercise production standing-care coordination, coat transactions, affinity and wheel wiring."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


ROOT = Path(__file__).resolve().parents[1]


def block(source, signature):
    start = source.index(signature)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


def implementation(path):
    return "\n".join(line for line in (ROOT / path).read_text().splitlines()
                     if not line.startswith("#include"))


pet = (ROOT / "drivables/HorsePetting.cpp").read_text()
command = (ROOT / "drivables/HorseCommandRuntime.cpp").read_text()
wheel = (ROOT / "drivables/HorseCommandMenu.cpp").read_text()
mount = (ROOT / "drivables/HorseMount.cpp").read_text()
actions = block((ROOT / "nvse/GameProcess.h").read_text(), "enum AnimAction") + ";\n"
fixture = r'''
#include <cassert>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include <functional>
#include <string>
using UInt32=unsigned;using UInt8=unsigned char;using SInt32=int;
constexpr unsigned MAX_PATH=260,LAYER_CAMERAPICK=1;
constexpr int _TRUNCATE=-1;
template<size_t N,class... A> void sprintf_s(char(&out)[N],const char* format,A... args){snprintf(out,N,format,args...);}
template<size_t N> void strcpy_s(char(&out)[N],const char* text){assert(strlen(text)<N);strcpy(out,text);}
template<size_t N> void strncpy_s(char(&out)[N],const char* text,int){snprintf(out,N,"%s",text);}
#include "drivables/HorseCoatPolicy.h"
#include "drivables/HorseTackPolicy.h"
#include "drivables/HorseCoat.h"
#include "drivables/HorseCoatWeather.h"
#include "drivables/HorseCoatCache.h"
#include "drivables/HorseAffinity.h"
#include "drivables/HorseJourney.h"
#include "drivables/HorseOwnershipPolicy.h"
#include "drivables/HorsePetApproach.h"
#include "drivables/HorseReciprocalCare.h"
#include "drivables/HorseCommandMenu.h"
namespace Drivables::HorseIntroduction {void CommandsUsed(){}}
struct NiVector3 {
 float x=0,y=0,z=0;NiVector3 PS()const{return *this;}
 NiVector3 operator-(NiVector3 b)const{return {x-b.x,y-b.y,z-b.z};}
};
struct NiNode{struct {float scale=1;} m_transformWorld;} roots[5];
struct TESForm {unsigned refID=0;bool actor=true,reference=true;bool IsActor(){return actor;}bool GetIsReference(){return reference;}};
struct TESObjectCELL {unsigned refID=5;void* worldSpace=nullptr;unsigned loadingStage=0;bool IsInterior(){return false;}} cell,otherCell{6};
struct BaseProcess {bool drawn=false,wants=false;int action=kAnimAction_None;
 bool IsWeaponOut(){return drawn;}bool GetWantsWeaponOut(){return wants;}int GetCurrentAction(){return action;}} process;
struct TESObjectREFR:TESForm {
 enum {kLifeState_Alive=0,kLifeState_Restrained=8};
 bool deleted=false,disabled=false,dead=false,inWater=false,isSwimming=false,combat=false;
 TESForm* baseForm=nullptr;TESObjectCELL* parentCell=&cell;NiNode* root=nullptr;
 BaseProcess* baseProcess=&process;NiVector3 position,rotation;float scale=1;unsigned lifeState=0;
 bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}bool GetDead(){return dead;}
 bool IsInCombat(bool){return combat;}bool GetSitSleepState(){return false;}bool GetHasKnockedState(){return false;}
 bool GetRestrained(){return lifeState==kLifeState_Restrained;}
 NiNode* GetRefNiNode(){return root;}float GetScale(){return scale;}
};
using Actor=TESObjectREFR;Actor horses[2],replacement;
Actor* live[2]={&horses[0],&horses[1]};
struct PlayerCharacter:Actor {

 void* animData1stPerson=nullptr;
 void* GetAnimData(){return nullptr;}
 bool third=true,pcInCombat=false,autoMove=false;
 static PlayerCharacter* GetSingleton();bool IsThirdPerson(){return third;}
 void ToggleFirstPerson(bool first){third=!first;}void SetWantsWeaponOut(bool out){baseProcess->wants=out;}
} player;
namespace IdleHandover { bool Busy(void*){return false;} }
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
void RequestThirdPerson(PlayerCharacter* pc){pc->ToggleFirstPerson(false);}
namespace Drivables {using ::RequestThirdPerson;}
struct InterfaceManager {int currentMode=1;} ui;
TESForm base;
TESForm* LookupForm(unsigned id){return id>=1&&id<=2?live[id-1]:nullptr;}
struct NVSESerializationInterface {
 std::vector<unsigned> data;unsigned at=0;
 bool OpenRecord(unsigned,unsigned){data.clear();return true;}void WriteRecord32(unsigned n){data.push_back(n);}
 unsigned ReadRecord32(){assert(at<data.size());return data[at++];}
 bool ResolveRefID(unsigned id,unsigned* out){*out=id;return id!=99;}
};
namespace Drivables {
struct Config {bool horseAffinity=true,horseAffinityMilestones=true;float horseAffinityGain=1;bool livingMount=true,horseAppearance=true;char mountNoun[24]="horse";} s_cfgGlobal;
struct {Config cfg;} s_session,*s_cur=&s_session;
namespace MountAbility {bool HorseBody(const Config& c){return c.livingMount&&c.horseAppearance;}bool Care(const Config& c){return HorseBody(c);}}
const char* MountNounOf(const void*){return "horse";}
HorseOwnershipPolicy::State saved;
std::function<void()> onMaterial,onMaterialRead,onMaterialClear,onStop,onLife,onFeedback,onDependency,onContact;
std::vector<std::string> messages;unsigned contacts=0,materialCalls=0,feedbacks=0;
bool materialOK=true,driving=false,mounting=false,paused=false,reciprocalBusy=false;
std::string paths[3];
void Fire(const std::function<void()>& source){auto callback=source;if(callback)callback();}
void Log(const char*,...){}
void CornerMessage(const char* message){messages.emplace_back(message);}
unsigned GetPlayerVehicle(){return 0;}
unsigned VehicleFilterInfo(Actor*,unsigned){return 1;}
namespace HorseAppearance {bool IsBase(unsigned id){return id==42;}}
namespace HorseCoatWeather {
 bool Raining(){return false;}
 unsigned ContextRevision(){return 1;}
 Exposure Probe(unsigned,float){return Exposure::Unknown;}
}
namespace HorseCoatMaterial {
 int Coat(unsigned id){Fire(onMaterialRead);return id>=1&&id<=2&&live[id-1]->root?int(id-1):-1;}
 void Clear(unsigned id){Fire(onMaterialClear);if(id<3&&materialOK)paths[id].clear();}
 void Reset(){for(unsigned i=1;i<=2;i++)Clear(i);}
 bool Apply(unsigned id,const char* diffuse,const char*,float){++materialCalls;Fire(onMaterial);if(!materialOK)return false;paths[id]=diffuse;return true;}
 bool Current(unsigned id){return id<3&&!paths[id].empty();}
 bool Audit(unsigned id){return Current(id);}
}
namespace HorseCoatCache {
 Status Request(const char* kind,const HorseCoatBuildPolicy::State& s,char* path,size_t size){
  snprintf(path,size,"cache\\%s_%u_d%u_w%u_i%u_s%u.dds",kind,s.coat,s.dirt,s.extent,s.intensity,s.sweat);return Status::Ready;
 }
 Status Diffuse(const HorseCoatBuildPolicy::State& s,char* path,size_t size){return Request("d",s,path,size);}
 Status Normal(const HorseCoatBuildPolicy::State& s,char* path,size_t size){return Request("n",s,path,size);}
}
enum {kHavokDirt=2,kHavokSand=18};
struct GroundProbePolicy {float above=0,below=0;bool ignoreWater=false;};
namespace SceneQueries {
 struct Context {void* body;unsigned frame;void* callback;};
 struct GroundRequest {NiVector3 position;unsigned filter;Actor* a;Actor* b;const GroundProbePolicy* policy;};
 struct GroundOutputs {float* height;int* material;void* base;void* owner;void* body;NiVector3* normal;void* trace;bool* materialKnown;unsigned* landTextureID;};
 bool ProbeGroundSelected(const Context&,const GroundRequest&,const GroundOutputs& out){*out.height=0;*out.material=2;*out.materialKnown=true;*out.normal={0,0,1};*out.landTextureID=0;return true;}
 bool ProbeWaterHeight(const NiVector3&,TESObjectCELL*,float& h){h=-FLT_MAX;return false;}
}
namespace HorseAffinityFeedback {
 void Reset(){}void Forget(unsigned){}void Update(float,bool){}
 void Report(unsigned,const HorseAffinityPolicy::Change& change,bool){if(change.after>change.before){++feedbacks;Fire(onFeedback);}}
}
namespace HorseOwnership {
 bool IsStabled(unsigned id){return saved.IsStabled(id);}
 bool SetBondForDebug(unsigned id,float p){return saved.SetBondForDebug(id,p);}
 HorseAffinityPolicy::Clock AffinityClock(){return saved.Clock();}
 void AdvanceAffinityClock(HorseAffinityPolicy::Clock dt){saved.AdvanceClock(dt);}
 HorseAffinityPolicy::Change AdvanceAffinityTravel(unsigned id,HorseAffinityPolicy::Clock n){return saved.Travel(id,n);}
 HorseAffinityPolicy::Change CommitAffinityCare(unsigned id,HorseAffinityPolicy::Care kind,bool completed,bool restored,unsigned gain){return saved.Care(id,kind,completed,restored,gain);}
 HorseAffinity::View AffinityView(unsigned id){auto* e=saved.Find(id);return e?HorseAffinity::View{true,false,e->experience.bond,e->affinity.stage,e->affinity.rewardAt>saved.Clock()?e->affinity.rewardAt-saved.Clock():0}:HorseAffinity::View{};}
}
namespace HorseAffinity {
 Scene ReadCareScene(unsigned id){auto* a=id>=1&&id<=2?live[id-1]:nullptr;return a&&a->root&&player.root&&!a->dead?Scene{reinterpret_cast<std::uintptr_t>(a),reinterpret_cast<std::uintptr_t>(a->root),reinterpret_cast<std::uintptr_t>(&player),reinterpret_cast<std::uintptr_t>(player.root)}:Scene{};}
 HorseAffinityTravel::Sample ReadRide(){return {};}
}
bool HorseCareDriving(){return driving;}bool HorseCareMounting(){return mounting;}
bool HorseCommandCanUseInventory(Actor* a){return a&&!a->deleted&&!a->dead&&a->root;}
Actor* ResolveWhistleHorse(unsigned id){return id>=1&&id<=2?live[id-1]:nullptr;}
bool ActorInWater(Actor* a){return a->inWater;}
bool AnySessionDriving(unsigned){return driving;}
float HorseWhistleDistance(Actor* a,Actor* b){return std::hypot(a->position.x-b->position.x,a->position.y-b->position.y);}
bool ConsoleIsOpen(){return paused;}namespace ConfigMenu {bool IsOpen(){return false;}}
void ReleaseHorseWaitForInteraction(unsigned){Fire(onDependency);}
unsigned HorseFollowRefID(){return 0;}void ClearHorseFollowPackage(bool,const char*){Fire(onDependency);}
unsigned HorseWhistleRefID(){return 0;}void ClearHorseWhistle(bool,const char*){Fire(onDependency);}
unsigned HorseFeedingRefID(){return 0;}void StopHorseFeeding(bool,const char*){Fire(onDependency);}
namespace HorseMount {void StopTetherIdle(Actor*){Fire(onDependency);}}
void StopLivingMountMovement(Actor*){Fire(onDependency);}
namespace HorseMovementTrace {enum class Event{FinishedPet,CancelledPet};void Begin(unsigned){}void Mark(unsigned,Event){}}
namespace HorseReciprocalCare {
 Sample next{Status::Waiting,0,false};
 unsigned begins=0;
 bool Begin(unsigned,bool,bool){++begins;return true;}
 bool Busy(){return reciprocalBusy;}void Stop(){Fire(onStop);reciprocalBusy=false;}
 Sample Update(float){return next;}void Withdraw(){next={Status::Cancelled,next.phase,false};}
}
namespace HorseReactions {void Touch(unsigned){++contacts;Fire(onContact);}
void StandingContact(unsigned, bool){++contacts;Fire(onContact);}}
namespace LivingMount {float WrapAngle(float a){return a;}}
void SetAngleZ(PlayerCharacter* p,float,float,float z){p->rotation.z=z;}


constexpr unsigned kAddr_SetLifeState=0x8A1800;
template<class R> R ThisCall(unsigned address,Actor* a,unsigned state){assert(address==kAddr_SetLifeState);a->lifeState=state;Fire(onLife);}
void StopHorsePetting(bool,const char*);bool BeginHorsePetting(Actor*,bool=false);
namespace WildHorses {
 bool eligible=false;unsigned called=0,tamed=0;
 bool CanTame(unsigned id){return id==1 && eligible;}
 void FinishTaming(unsigned id,bool success){assert(CanTame(id));++called;tamed+=success;}
}
}
namespace HorseHoofSurface {bool Snow(unsigned id){return id==77;}}
'''

pet_parts = "namespace Drivables {\n" + block(pet, "struct HorsePettingState") + ";\n"
pet_parts += pet[pet.index("\tstatic HorsePettingState s_horsePetting;"):pet.index("\tbool HorsePettingActive(")]
pet_parts += "\n".join(block(pet, signature) for signature in (
    "const char* HorsePettingReason(Actor* horse)",
    "void StopHorsePetting(bool completed, const char* reason)",
    "bool BeginHorsePetting(Actor* horse, bool taming)",
    "static bool UpdateHorsePetHolster(PlayerCharacter* player, float dt)",
    "static float PetRootScale(",
    "static bool TurnForHorsePet(",
    "static void UpdateHorsePetApproach(",
    "void UpdateHorsePetting(float dt, InterfaceManager* ui)",
    "void ResetHorsePetIdleStop()")) + "\n}\n"

ui_fixture = r'''
namespace Drivables {
constexpr unsigned kHorseCommandHoldMS=350;constexpr float kHorseStaminaCapacity=100;
static void MountView(HorseCommandMenu::View&,Actor*){}
bool loadCurrent=true;
static bool LoadContext(HorseCommandMenu::View&,Actor*){return loadCurrent;}
unsigned GetTickCount(){return 1000;}bool HorseCommandInputHeld(){return true;}bool BeginHorseCommandMount(unsigned){return true;}
bool HorseIsTethered(Actor*){return false;}float VehicleCurrentHealth(Actor*){return 100;}float VehicleBaseHealth(Actor*){return 100;}
bool HorseCareStaminaEnabled(){return true;}float HorseCareRestingStamina(Actor*){return 100;}
TESForm* HorseFeedForm(){return nullptr;}int RefItemCount(TESObjectREFR*,TESForm*){return 0;}
namespace HorseStimpak {struct Status{bool needed=false;int count=0;};Status Read(Actor*){return {};}}
namespace RiderFitness {void LameLegs(Actor*,char* text,unsigned){*text=0;}}
namespace Trailer {bool IsHitched(unsigned){return false;}}
namespace HorseTetherRest {bool IsWellRested(unsigned){return false;}}
namespace HorseLead {bool Active(unsigned){return false;}const char* BeginReason(Actor*){return nullptr;}}
namespace WildHorses {bool Untamed(unsigned){return false;}}
namespace HorseOwnership {
 enum {kCommandFollow=1,kCommandWait=2};
 struct StableHorseInfo {HorseCompanionDisplay::View companion;bool stabled=true,dead=false,hostile=false,active=false,stolen=false,requiresTheft=false,ridden=false;unsigned command=0;
  struct {char displayName[64]="Horse";} name;HorseExperiencePolicy::State experience;HorseAffinity::Display affinity;};
 bool AwaitsName(unsigned){return false;}
 bool GetHorseInfo(unsigned id,StableHorseInfo& info){auto* e=saved.Find(id);if(!e)return false;info.experience=e->experience;info.affinity=HorseAffinity::Describe(AffinityView(id));return true;}
}
namespace HorseCommandMenu {
 View lastView;unsigned shown=0;bool Show(const View& v){lastView=v;++shown;return true;}
 struct HorseCommandWheel {
  View view;bool HorseNeedsFeed()const{return true;}
  bool SlotEnabled(unsigned)const;Action SlotAction(unsigned)const;
  const char* SlotLabel(unsigned)const;const char* SlotContext(unsigned)const;
 };
}
}
'''
ui_parts = "namespace Drivables {\n" + block(command, "struct PendingHorseActivation") + ";\nstatic PendingHorseActivation s_pendingHorseActivation;\n"
ui_parts += block(command, "void UpdatePendingHorseActivation(InterfaceManager* ui)") + "\n}\n"
ui_parts += "namespace Drivables::HorseCommandMenu {\n" + "\n".join(block(wheel, signature) for signature in (
    "bool HorseCommandWheel::SlotEnabled(UInt32 slot) const",
    "Action HorseCommandWheel::SlotAction(UInt32 slot) const",
    "const char* HorseCommandWheel::SlotLabel(UInt32 slot) const",
    "const char* HorseCommandWheel::SlotContext(UInt32 slot) const")) + "\n}\n"

mounted_fixture = r'''
namespace Drivables {void ResetDriveByFire(){}}
namespace Drivables::HorseReactions {bool MovingPat(unsigned,unsigned){return false;}}
namespace Drivables::HorseMount {
struct MountedPat {bool active=false;float progress=0;HorseAffinity::Token affinityToken=0;};
struct Rider {bool active=true,mountArmed=false,deathActive=false,hitActive=false,seenActive=false;
 unsigned riderRefID=0x14,horseRefID=1;float mountHold=0,dismountHold=0,swingHold=0,retry=0;unsigned action=0,currentClip=0;void* current=nullptr;MountedPat pat;} s_player;
struct TESIdleForm{} own;struct AnimIdle {TESIdleForm* idleForm=&own;};
struct AnimData {void* nSceneRoot=&own;AnimIdle* idleAnim=nullptr;AnimIdle* queuedIdleAnim=nullptr;} animation;
TESIdleForm* s_forms[]={&own};constexpr unsigned kPat=0,kNoClip=999;
struct Reaction {bool still=true;} reaction;Reaction& ReactionState(unsigned){return reaction;}
namespace HorseAction {bool Active(unsigned){return false;}}
AnimData* BodyAnimData(Rider&,Actor*){return &animation;}bool IsOurs(TESIdleForm* f){return f==&own;}
void ReleasePatIdle(AnimData*,bool){}
}
'''
mounted_parts = "namespace Drivables::HorseMount {\n" + block(mount, "static void StopPat(Rider& r, Actor* rider, bool completed, const char* reason)") + "\n"
mounted_parts += block(mount, "bool RequestPat(PlayerCharacter* pc)") + "\n}\n"

checks = r'''
using namespace Drivables;
unsigned checks=0;
void Check(bool value){++checks;assert(value);}
void Fresh(float dirt=1,bool wet=false){
 for(auto& root:roots)root.m_transformWorld.scale=1;
 WildHorses::eligible=false;WildHorses::called=WildHorses::tamed=0;
 onMaterial=onMaterialRead=onMaterialClear=onStop=onLife=onFeedback=onDependency=onContact={};
 HorseCoat::OnWorldReset(false);HorseAffinity::Reset();saved.Clear();s_cfgGlobal={};
 s_horsePetting={};s_petStarting=s_petFinishing=s_petIdleStopping=false;
 driving=mounting=paused=reciprocalBusy=false;materialOK=true;contacts=feedbacks=materialCalls=0;messages.clear();
 HorseCoat::s_enabled=true;HorseCoat::s_clock=0;HorseCoat::s_tick=0;
 process={};player={};player.refID=0x14;player.root=&roots[2];player.position={42.5f,59,0};base.refID=42;
 for(unsigned i=0;i<2;i++){horses[i]={};horses[i].refID=i+1;horses[i].baseForm=&base;horses[i].root=&roots[i];live[i]=&horses[i];saved.RegisterStable(i+1,0,HorseOwnershipPolicy::kOwned);}
 HorseCoatPolicy::State coat;coat.dirt=dirt;coat.wet[0]=wet?.8f:0;HorseCoat::Write(1,coat);HorseCoat::Write(2,coat);
 assert(HorseCoat::Render(1,coat)&&HorseCoat::Render(2,coat));
 HorseReciprocalCare::next={HorseReciprocalCare::Status::Waiting,0,false};HorseMount::s_player={};HorseCommandMenu::shown=0;
}
void AtContact(){s_horsePetting.holstering=s_horsePetting.approaching=false;s_horsePetting.inputGate.sampled=true;}
void Contact(){AtContact();HorseReciprocalCare::next={HorseReciprocalCare::Status::Playing,1.2f,true};UpdateHorsePetting(.1f,&ui);}
void Finish(){HorseReciprocalCare::next={HorseReciprocalCare::Status::Completed,3.6f,false};UpdateHorsePetting(.1f,&ui);}
void WorldReset(){StopHorsePetting(false,"world-reset");ResetHorsePetIdleStop();HorseCoat::OnWorldReset(false);HorseAffinity::Reset();}
HorseAffinity::Care PendingKind(){for(const auto& pending:HorseAffinity::s_pending)if(pending.horse==1)return pending.kind;assert(false);return HorseAffinity::Care::Pat;}
unsigned PendingCount(){unsigned n=0;for(const auto& p:HorseAffinity::s_pending)n+=p.horse!=0;return n;}
void Wheel(){s_pendingHorseActivation={1,0};UpdatePendingHorseActivation(&ui);}
int main(){
 for(bool dirty:{false,true})for(bool tame:{false,true})for(bool cancel:{false,true}){
  Fresh(dirty ? 1.f : 0.f);HorseReciprocalCare::begins=0;WildHorses::eligible=tame;player.root->m_transformWorld.scale=.8f;
  player.position={42.5f,59,0};player.rotation.z=-1.5707963f;
  Check(BeginHorsePetting(live[0],tame));
  s_horsePetting.inputGate.sampled=true;
  for(unsigned step=0;step<35 && s_horsePetting.horseRefID;++step){
   if(!s_horsePetting.approaching){
    Check(HorseReciprocalCare::begins==1 && !WildHorses::tamed);
    if(cancel)s_horsePetting.cancelControl=0;
    using Status=HorseReciprocalCare::Status;
    if(contacts) HorseReciprocalCare::next={Status::Completed,3.6f,false};
    else HorseReciprocalCare::next={Status::Playing,1.2f,true};
   }
   UpdateHorsePetting(.1f,&ui);
  }
  Check(!s_horsePetting.horseRefID && !live[0]->GetRestrained() && !PendingCount());
  Check(HorseReciprocalCare::begins==1 && contacts==unsigned(!cancel) && player.root->m_transformWorld.scale==.8f);
  Check(WildHorses::called==unsigned(tame) && WildHorses::tamed==unsigned(tame && !cancel));
  Check(HorseCoat::Dirt(1)==(dirty && (tame || cancel) ? 1 : 0));
  Check(HorseAffinity::Get(1).bond==(!tame && !cancel ? 100 : 0));
 }
 Fresh();Check(BeginHorsePetting(live[0]));Check(s_horsePetting.brushing&&s_horsePetting.brushToken&&PendingKind()==HorseAffinity::Care::Brush&&PendingCount()==1);
 auto first=s_horsePetting.brushToken;Check(!BeginHorsePetting(live[1])&&PendingCount()==1);
 Contact();Check(contacts==1&&HorseCoat::Dirt(1)==1&&HorseAffinity::Get(1).bond==0);Finish();
 Check(HorseCoat::Dirt(1)==0&&paths[1].empty()&&HorseCoat::Dirt(2)==1&&!paths[2].empty()&&HorseAffinity::Get(1).bond==100&&feedbacks==1);
 Check(messages.back()=="Your horse's coat is clean.");
 Check(HorseCoat::CompleteBrush(first,true)==0);StopHorsePetting(true,"duplicate");Check(HorseAffinity::Get(1).bond==100);
 Check(BeginHorsePetting(live[0]));Check(!s_horsePetting.brushToken&&PendingKind()==HorseAffinity::Care::Pat);Contact();Finish();
 Check(HorseCoat::Dirt(1)==0&&paths[1].empty()&&HorseCoat::Dirt(2)==1&&!paths[2].empty()&&HorseAffinity::Get(1).bond==100&&feedbacks==1);
 {auto dusty=HorseCoat::Read(1);dusty.dirt=1;Check(HorseCoat::Render(1,dusty));HorseCoat::Write(1,dusty);}Check(BeginHorsePetting(live[0])&&s_horsePetting.brushToken>first);Contact();Finish();
 Check(HorseCoat::Dirt(1)==0&&paths[1].empty()&&HorseAffinity::Get(1).bond==100&&feedbacks==1);
 Check(HorseAffinity::Get(1).careRemaining==HorseAffinityPolicy::kCareCooldown);
 Fresh(0);Check(BeginHorsePetting(live[0]));Check(!s_horsePetting.brushing&&!s_horsePetting.brushToken&&PendingKind()==HorseAffinity::Care::Pat);Contact();Finish();Check(HorseAffinity::Get(1).bond==100);
 Fresh(.15f);Check(BeginHorsePetting(live[0]));Contact();Finish();Check(HorseCoat::Dirt(1)==0&&HorseAffinity::Get(1).bond==100);
 Fresh(.149f);Check(BeginHorsePetting(live[0]));Check(!s_horsePetting.brushing);Contact();Finish();Check(HorseCoat::Dirt(1)==.149f&&HorseAffinity::Get(1).bond==100);
 Fresh();s_cfgGlobal.horseAffinity=false;Check(BeginHorsePetting(live[0]));Contact();Finish();Check(HorseCoat::Dirt(1)==0&&HorseAffinity::Get(1).bond==0);
 Fresh();s_cfgGlobal.horseAffinityGain=2;Check(BeginHorsePetting(live[0]));Contact();Finish();Check(HorseAffinity::Get(1).bond==200);
 Fresh();auto wet=HorseCoat::Read(1);wet.wet[0]=.9f;wet.wet[1]=.6f;wet.wet[2]=.2f;HorseCoat::Write(1,wet);
 Check(BeginHorsePetting(live[0]));Contact();Finish();auto brushed=HorseCoat::Read(1);Check(brushed.dirt==0&&brushed.wet[0]==.9f&&brushed.wet[1]==.6f&&brushed.wet[2]==.2f);
 Fresh();wet=HorseCoat::Read(1);wet.wet[0]=.8f;wet.sweat=.9f;HorseCoat::Write(1,wet);
 Check(BeginHorsePetting(live[0]));Contact();Finish();brushed=HorseCoat::Read(1);
 Check(brushed.dirt==0&&brushed.wet[0]==.8f&&brushed.sweat==.9f&&HorseAffinity::Get(1).bond==100);
 Check(paths[1]=="cache\\d_0_d0_w1_i2_s2.dds");
 Fresh();wet=HorseCoat::Read(1);wet.sweat=1;HorseCoat::Write(1,wet);
 Check(BeginHorsePetting(live[0]));Contact();Finish();brushed=HorseCoat::Read(1);
 Check(brushed.dirt==0&&brushed.sweat==1&&paths[1]=="cache\\d_0_d0_w0_i0_s2.dds");
 Fresh();Check(BeginHorsePetting(live[0]));Contact();auto washed=HorseCoat::Read(1);washed.dirt=.1f;HorseCoat::Write(1,washed);Finish();Check(HorseCoat::Dirt(1)==0&&HorseAffinity::Get(1).bond==0);
 Fresh();Check(BeginHorsePetting(live[0]));Contact();HorseCoat::s_clock+=61;Finish();Check(HorseCoat::Dirt(1)==1&&HorseAffinity::Get(1).bond==0);
 for(bool contacted:{false,true}){Fresh();Check(BeginHorsePetting(live[0]));if(contacted)Contact();StopHorsePetting(false,"cancel");Check(HorseCoat::Dirt(1)==1&&HorseAffinity::Get(1).bond==0&&!PendingCount());}
 for(auto status:{HorseReciprocalCare::Status::Failed,HorseReciprocalCare::Status::Cancelled}){Fresh();Check(BeginHorsePetting(live[0]));AtContact();HorseReciprocalCare::next={status,.5f,false};UpdateHorsePetting(.1f,&ui);Check(HorseCoat::Dirt(1)==1&&HorseAffinity::Get(1).bond==0&&!contacts);}
 Fresh();Check(BeginHorsePetting(live[0]));Contact();materialOK=false;Finish();Check(HorseCoat::Dirt(1)==1&&HorseAffinity::Get(1).bond==0);
 Fresh();Check(BeginHorsePetting(live[0]));Contact();horses[0].root=&roots[3];Finish();Check(HorseCoat::Dirt(1)==1&&HorseAffinity::Get(1).bond==0&&HorseCoat::Dirt(2)==1);
 Fresh();Check(BeginHorsePetting(live[0]));Contact();horses[0].parentCell=&otherCell;Finish();Check(HorseCoat::Dirt(1)==1&&HorseAffinity::Get(1).bond==0);
 Fresh();Check(BeginHorsePetting(live[0]));Contact();replacement=horses[0];replacement.root=&roots[3];live[0]=&replacement;Finish();Check(HorseCoat::Dirt(1)==1&&HorseAffinity::Get(1).bond==0&&HorseCoat::Dirt(2)==1);
 Fresh(1,true);Check(BeginHorsePetting(live[0]));Contact();onMaterial=[](){onMaterial={};replacement=horses[0];replacement.root=&roots[3];live[0]=&replacement;HorseCoatPolicy::State newer;newer.dirt=.8f;newer.wet[0]=.3f;HorseCoat::Write(1,newer);};Finish();Check(HorseCoat::Dirt(1)==.8f&&HorseCoat::Read(1).wet[0]==.3f&&HorseCoat::Dirt(2)==1&&HorseAffinity::Get(1).bond==0);
 for(unsigned boundary=0;boundary<3;boundary++){
  Fresh(1,true);Check(BeginHorsePetting(live[0]));Contact();
  auto reset=[](){onMaterial=onStop=onLife={};WorldReset();};
  if(boundary==0)onStop=reset;else if(boundary==1)onLife=reset;else onMaterial=reset;
  Finish();Check(HorseCoat::Read(1).dirt==0&&HorseAffinity::Get(1).bond==0&&!PendingCount()&&!s_horsePetting.horseRefID);
 }
 for(bool cleanResult:{false,true}){
  Fresh(1,!cleanResult);Check(BeginHorsePetting(live[0]));Contact();
  auto reset=[](){onMaterial=onMaterialClear={};WorldReset();horses[0].root=&roots[3];HorseCoatPolicy::State newer;newer.dirt=.8f;newer.wet[0]=.3f;HorseCoat::Write(1,newer);};
  if(cleanResult)onMaterialClear=reset;else onMaterial=reset;
  Finish();Check(HorseCoat::Dirt(1)==.8f&&HorseCoat::Read(1).wet[0]==.3f&&HorseAffinity::Get(1).bond==0&&!s_horsePetting.horseRefID);
 }
 for(unsigned boundary=0;boundary<4;boundary++){
  Fresh(1,true);Check(BeginHorsePetting(live[0]));Contact();unsigned attempts=0;
  auto attempt=[&](){++attempts;Check(!BeginHorsePetting(live[1]));StopHorsePetting(false,"nested-stop");};
  if(boundary==0)onStop=attempt;else if(boundary==1)onLife=attempt;else if(boundary==2)onMaterial=attempt;else onFeedback=attempt;
  Finish();Check(attempts==1&&!s_horsePetting.horseRefID&&HorseCoat::Dirt(2)==1&&HorseAffinity::Get(2).bond==0&&!s_petFinishing);
 }
 Fresh();onDependency=[](){onDependency={};WorldReset();};Check(!BeginHorsePetting(live[0])&&!PendingCount());
 Fresh();onLife=[](){onLife={};WorldReset();};Check(!BeginHorsePetting(live[0])&&!PendingCount()&&!s_horsePetting.horseRefID);
 Fresh();onMaterialRead=[](){onMaterialRead={};WorldReset();};Check(!BeginHorsePetting(live[0])&&!PendingCount()&&!s_horsePetting.horseRefID);
 Fresh();loadCurrent=false;Wheel();Check(!HorseCommandMenu::shown);loadCurrent=true;
 Fresh();Wheel();HorseCommandMenu::HorseCommandWheel menu{HorseCommandMenu::lastView};Check(HorseCommandMenu::shown==1&&menu.SlotEnabled(5));Check(!strcmp(menu.SlotLabel(5),"Brush")&&strstr(menu.SlotContext(5),"Brush dust")&&menu.SlotAction(5)==HorseCommandMenu::kActionPet);
 Check(BeginHorsePetting(live[0]));Contact();Finish();Wheel();menu.view=HorseCommandMenu::lastView;Check(menu.SlotEnabled(5)&&!strcmp(menu.SlotLabel(5),"Pet")&&strstr(menu.SlotContext(5),"few minutes"));
 Fresh(0);Wheel();menu.view=HorseCommandMenu::lastView;Check(!strcmp(menu.SlotLabel(5),"Pet")&&strstr(menu.SlotContext(5),"Stroke"));
 Fresh();player.pcInCombat=true;Wheel();menu.view=HorseCommandMenu::lastView;Check(!menu.SlotEnabled(5)&&strstr(menu.SlotContext(5),"safe and standing"));
 Fresh();driving=true;Check(!BeginHorsePetting(live[0]));Check(HorseMount::RequestPat(&player));Check(PendingKind()==HorseAffinity::Care::Pat&&HorseCoat::Dirt(1)==1);
 HorseMount::StopPat(HorseMount::s_player,&player,true,"mounted-complete");Check(HorseCoat::Dirt(1)==1&&HorseAffinity::Get(1).bond==100);
 printf("HorseBrushingHarness: %u production coordinator, coat, affinity, wheel and mounted-boundary checks passed\n",checks);
}
'''

with TemporaryDirectory(prefix="horse-brushing-") as directory:
    cpp, executable = Path(directory) / "test.cpp", Path(directory) / "test"
    cpp.write_text(actions + fixture + implementation("drivables/HorseCoat.cpp")
                   + implementation("drivables/HorseJourney.cpp") + implementation("drivables/HorseAffinity.cpp") + pet_parts
                   + ui_fixture + ui_parts + mounted_fixture + mounted_parts + checks)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined",
                    "-fno-omit-frame-pointer", "-Wno-multichar", "-I", str(ROOT),
                    str(cpp), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
