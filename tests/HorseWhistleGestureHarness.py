"""exercise production whistle sequencing against native idle/holster contracts offline."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/HorseWhistle.cpp").read_text()
mount = (root / "drivables/HorseMount.cpp").read_text()


def block(text, name):
    start = text.index(name)
    brace = text.index("{", start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


actions = block((root / "nvse/GameProcess.h").read_text(), "enum AnimAction") + ";\n"
state = block(source, "struct HorseWhistleGesture") + ";\n"
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>
using UInt32=unsigned int;
struct Actor;
struct TESIdleForm {
 enum { eIFgf_groupIdle=0,eIFgf_groupSpecialIdle=7 };
 unsigned refID=0; int typeID=1; struct { unsigned groupFlags=eIFgf_groupIdle; } data;
} ownForm,bodyForm,foreignForm;
using TESForm=TESIdleForm;
constexpr int kFormType_TESIdleForm=1,kChairDynamicIdle=2;
struct NiControllerSequence { enum { kState_Animating=1,kState_EaseIn=2,kState_TransSource=4,kState_TransDest=5 }; };
struct BSAnimGroupSequence : NiControllerSequence {
 unsigned state=1; float lastScaledTime=0,beginKeyTime=0,endKeyTime=2,frequency=1;
} sequence,bodySequence;
struct AnimIdle { TESIdleForm* idleForm=&ownForm; BSAnimGroupSequence* agSequence=&sequence; unsigned unk08=1,unk10=0;} ownIdle,bodyIdle,foreignIdle;
unsigned plays=0,holsters=0,calls=0,stops=0;
bool deferStop=false,reenterHolster=false,reenterPlay=false,reenterCall=false,available=true;
struct AnimData {
 void* controllerMngr=this;unsigned byte0CD=0;
 Actor* actor=nullptr; void* nSceneRoot=(void*)1;
 AnimIdle* idleAnim=nullptr; AnimIdle* queuedIdleAnim=nullptr;
 BSAnimGroupSequence* animSequence[8]={};
 void BlendSequence(unsigned slot){animSequence[slot]=nullptr;}
 void PlayIdle(TESIdleForm*);
 void StopIdle();
} data,body;
struct BaseProcess {
 bool drawn=false,wants=false; int action=kAnimAction_None;
 AnimData* bodyData=&body; AnimData* GetAnimData(){return bodyData;}
 bool IsWeaponOut(){return drawn;} bool GetWantsWeaponOut(){return wants;}
 int GetCurrentAction(){return action;}
} process;
struct Actor : TESForm { BaseProcess* baseProcess=&process; };
struct PlayerCharacter : Actor {
 AnimData* animData1stPerson=&::data;
 void* parentCell=(void*)1;
 bool third=false,dead=false,sitting=false,knocked=false,water=false,outdoors=true;
 bool IsThirdPerson(){return third;} bool GetDead(){return dead;}
 bool GetSitSleepState(){return sitting;} bool GetHasKnockedState(){return knocked;}
 static PlayerCharacter* GetSingleton(); void SetWantsWeaponOut(bool);
} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return available?&player:nullptr;}
bool s_driving=false,s_mountPhase=false,s_whistleIdleStopping=false,s_whistleIdleStoppingThirdPerson=false;
bool HorseWhistleDriving(){return s_driving;}
bool HorseWhistleMounting(){return s_mountPhase;}
namespace HorseOwnership { UInt32 active=42; UInt32 ActiveHorseRefID(){return active;} }
bool HorseWhistlePlayerOutdoors(PlayerCharacter* p){return p&&p->outdoors;}
bool ActorInWater(PlayerCharacter* p){return p->water;}
void Log(const char*,...){}
namespace Drivables { TESForm* LookupForm(unsigned id){return id==0x14?static_cast<TESForm*>(&player):&ownForm;} }
TESIdleForm* BuildForm(TESIdleForm*,const char* path,bool){return std::strstr(path,"Whistle3rd")?&bodyForm:&ownForm;}
template<class R> R ThisCall(unsigned address,AnimData* d,AnimIdle** slot){
 assert(address==0x498670);++stops;*slot=nullptr;return R();
}
template<class R> R ThisCall(unsigned address,AnimData* d,bool cancelQueue,bool immediate){
 assert(address==0x498910&&!cancelQueue&&!immediate);++stops;
 if(!deferStop){d->idleAnim=d->queuedIdleAnim;d->queuedIdleAnim=nullptr;}
 return R();
}
void AnimData::StopIdle(){++stops;if(!deferStop)idleAnim=queuedIdleAnim=nullptr;}
void StartHorseWhistle(bool animate);
class TESObjectREFR {};
namespace IdleQueue {bool Live(AnimData*d,Actor*a){return d&&a&&d->actor==a&&!d->byte0CD&&d->nSceneRoot&&d->controllerMngr;}bool Available(AnimData*d,Actor*a){return Live(d,a)&&!d->queuedIdleAnim;}}
#include "drivables/RideContinuation.h"
namespace Drivables {
 void* s_cur=nullptr; unsigned s_cycleAPGeneration=0,s_vehRefID=0;
 bool s_driveActive=false,s_driving=false;
 TESObjectREFR* ResolveVehicleRef(unsigned){return nullptr;}
}
'''

core = (root / "Drivables.cpp").read_text()
continuation = "namespace Drivables {\n" + block(core, "RideContinuation::Token RideContinuation::Capture(") + "\n"
continuation += block(core, "bool RideContinuation::Current(") + "\n}\n"
idle_code = block((root / "drivables/IdleCleanup.h").read_text(), "namespace IdleCleanup") + "\n"
idle_code += "namespace HorseMount {\nstatic TESIdleForm* s_whistleForm=nullptr;\nstatic TESIdleForm* s_whistleBodyForm=nullptr;\n"
for name in ("static bool FormOwned(", "static BSAnimGroupSequence* FormSequence(",
             "static bool SequenceActive(", "static void StopOwnedIdle(",
             "AnimData* WhistleAnimData(", "bool BeginWhistleIdle(", "bool WhistleIdleOwned(",
             "float WhistleIdleProgress(", "void LogWhistleIdle(", "void StopWhistleIdle("):
    idle_code += block(mount, name) + "\n"
idle_code += "}\n"
production = block(source, "static void StopHorseWhistleGesture(") + "\n"
production += block(source, "static void UpdateHorseWhistleGesture(") + "\n"
request = block(source[source.index("static void StartHorseWhistle("):], "if (animate)")
production += "void QueueRequest(PlayerCharacter* player, UInt32 refID, bool animate=true){\n" + request + "\n}\n"

tests = r'''
void PlayerCharacter::SetWantsWeaponOut(bool value){
 assert(!value);++holsters;process.wants=false;
 if(reenterHolster){StopHorseWhistleGesture("reset");available=false;}
}
void AnimData::PlayIdle(TESIdleForm* form){
 assert(actor==&player&&nSceneRoot);
 assert((this==&data&&form==&ownForm)||(this==&body&&form==&bodyForm));
 assert(!process.drawn&&!process.wants&&process.action==kAnimAction_None);
 ++plays;queuedIdleAnim=this==&body?&bodyIdle:&ownIdle;
 if(reenterPlay){StopHorseWhistleGesture("reset");available=false;}
}
void StartHorseWhistle(bool animate){
 assert(!animate);++calls;
 if(reenterCall){StopHorseWhistleGesture("reset");available=false;}
}
void Reset(){
 data={};body={};player={};process={};sequence={};bodySequence={};ownIdle={};bodyIdle={};foreignIdle={};
 data.actor=body.actor=&player;player.refID=0x14;foreignIdle.idleForm=&foreignForm;
 bodyIdle.idleForm=&bodyForm;bodyIdle.agSequence=&bodySequence;
 s_horseWhistleGesture={};s_horseWhistleGesture.horseRefID=42;
 HorseOwnership::active=42;
 plays=holsters=calls=stops=0;available=true;
 deferStop=reenterHolster=reenterPlay=reenterCall=false;
 s_driving=s_mountPhase=s_whistleIdleStopping=s_whistleIdleStoppingThirdPerson=false;
}
void Step(float dt=.1f,bool gameplay=true){UpdateHorseWhistleGesture(dt,gameplay);}
void Activate(float time=0){data.animSequence[ownForm.data.groupFlags]=&sequence;data.idleAnim=&ownIdle;data.queuedIdleAnim=nullptr;sequence.lastScaledTime=time;}
void SelectStandingIdle(AnimData& selected,BSAnimGroupSequence& standing){
 //animation::startgroup (0x4949a0) replaces only the selected sequence slot
 if(auto* previous=selected.animSequence[TESIdleForm::eIFgf_groupIdle])
  previous->state=NiControllerSequence::kState_TransSource;
 selected.animSequence[TESIdleForm::eIFgf_groupIdle]=&standing;
}
int main(){
 Reset();process.drawn=process.wants=true;Step();assert(holsters==1&&!plays);
 for(int i=0;i<10;++i)Step();assert(holsters==1&&!plays);
 process.drawn=false;process.action=kAnimAction_Unequip_Weapon;Step();assert(!plays);
 process.action=kAnimAction_None;Step();assert(plays==1&&!calls&&body.idleAnim==nullptr);
 Step();assert(!calls&&!s_horseWhistleGesture.seen);
 Activate(.5f);Step();assert(!calls&&s_horseWhistleGesture.seen);
 Activate(.66f);Step();Step();assert(calls==1);
 Activate(2);Step();assert(!s_horseWhistleGesture.horseRefID&&!data.idleAnim);
 for(auto action:{kAnimAction_Equip_Weapon,kAnimAction_Unequip_Weapon,kAnimAction_Reload,
     kAnimAction_ReloadLoopStart,kAnimAction_ReloadLoopEnd,kAnimAction_ReloadLoop}){
  Reset();process.action=action;Step();assert(!plays);
  process.action=kAnimAction_None;Step();assert(plays==1);
 }
 Reset();process.drawn=process.wants=true;for(int i=0;i<60;++i)Step();
 assert(holsters==1&&!plays&&!calls&&!s_horseWhistleGesture.horseRefID);
 Reset();Step();for(int i=0;i<20;++i)Step();assert(calls==1&&!s_horseWhistleGesture.horseRefID);
 Reset();Step();Activate(.2f);Step();data.idleAnim=&foreignIdle;Step();
 assert(!calls&&!s_horseWhistleGesture.horseRefID&&data.idleAnim==&foreignIdle);
 for(int reason=0;reason<10;++reason){
  Reset();Step();Activate(.2f);Step();
  if(reason==0)player.third=true;
  if(reason==1)player.dead=true;
  if(reason==2)player.sitting=true;
  if(reason==3)player.knocked=true;
  if(reason==4)player.water=true;
  if(reason==5)player.outdoors=false;
  if(reason==6)s_mountPhase=true;
  if(reason==7)HorseOwnership::active=99;
  if(reason==8)process.wants=true;
  Step(.1f,reason!=9);assert(!calls&&!s_horseWhistleGesture.horseRefID&&!data.idleAnim);
 }
 Reset();Step(std::numeric_limits<float>::quiet_NaN());Step(0);assert(!plays);
 Reset();data.nSceneRoot=nullptr;assert(!HorseMount::BeginWhistleIdle(&player,false));
 Reset();data.actor=nullptr;assert(!HorseMount::BeginWhistleIdle(&player,false));
 Reset();player.third=true;assert(!HorseMount::BeginWhistleIdle(&player,false));
 Reset();data.idleAnim=&foreignIdle;assert(!HorseMount::BeginWhistleIdle(&player,false));
 Reset();Step();Activate(.1f);data.queuedIdleAnim=&foreignIdle;
 StopHorseWhistleGesture("reset");assert(data.idleAnim==&foreignIdle&&!data.queuedIdleAnim);
 Reset();Step();data.idleAnim=&foreignIdle;
 StopHorseWhistleGesture("reset");assert(data.idleAnim==&foreignIdle&&!data.queuedIdleAnim);
 Reset();Step();Activate(.1f);deferStop=true;StopHorseWhistleGesture("reset");
 assert(s_whistleIdleStopping&&!s_horseWhistleGesture.horseRefID);
 Step();assert(s_whistleIdleStopping);deferStop=false;Step();assert(!s_whistleIdleStopping&&!data.idleAnim);
 Reset();process.wants=process.drawn=true;reenterHolster=true;Step();
 assert(!available&&!s_horseWhistleGesture.horseRefID&&!plays);
 Reset();reenterPlay=true;Step();assert(!available&&!s_horseWhistleGesture.horseRefID&&!calls);
 Reset();Step();Activate(.7f);reenterCall=true;Step();assert(calls==1&&!available&&!s_horseWhistleGesture.horseRefID);

 for(bool third:{false,true}){
  Reset();s_horseWhistleGesture={};player.third=third;QueueRequest(&player,42);
  assert(s_horseWhistleGesture.horseRefID==42&&s_horseWhistleGesture.thirdPerson==third);
  Reset();player.third=third;s_horseWhistleGesture.thirdPerson=third;
  auto& selected=third?body:data;auto& other=third?data:body;
  auto* idle=third?&bodyIdle:&ownIdle;auto& seq=third?bodySequence:sequence;
  process.drawn=process.wants=true;Step();assert(holsters==1&&!plays);
  process.drawn=false;Step();assert(plays==1&&selected.queuedIdleAnim==idle&&!other.queuedIdleAnim);
  selected.idleAnim=idle;selected.queuedIdleAnim=nullptr;seq.lastScaledTime=.3f;Step();assert(!calls);
  seq.lastScaledTime=.66f;Step();Step();assert(calls==1);
  other.idleAnim=&foreignIdle;player.third=!third;deferStop=true;Step();
  assert(s_whistleIdleStopping&&s_whistleIdleStoppingThirdPerson==third&&other.idleAnim==&foreignIdle);
  Step();assert(s_whistleIdleStopping);deferStop=false;Step();
  assert(!s_whistleIdleStopping&&!selected.idleAnim&&other.idleAnim==&foreignIdle);
  Reset();player.third=third;s_horseWhistleGesture.thirdPerson=third;
  Step();selected.idleAnim=idle;selected.queuedIdleAnim=&foreignIdle;
  StopHorseWhistleGesture("reset");assert(selected.idleAnim==&foreignIdle&&!selected.queuedIdleAnim);
  Reset();player.third=third;s_horseWhistleGesture.thirdPerson=third;
  Step();for(int i=0;i<20;++i)Step();assert(calls==1&&!s_horseWhistleGesture.horseRefID);
  Reset();player.third=third;s_horseWhistleGesture.thirdPerson=third;
  process.wants=true;reenterHolster=true;Step();assert(!available&&!plays&&!s_horseWhistleGesture.horseRefID);
  Reset();player.third=third;s_horseWhistleGesture.thirdPerson=third;
  reenterPlay=true;Step();assert(!available&&!s_horseWhistleGesture.horseRefID&&!calls);
 }
 for(bool third:{false,true}){
  Reset();player.third=third;s_horseWhistleGesture.thirdPerson=third;Step();
  auto& selected=third?body:data;auto* idle=third?&bodyIdle:&ownIdle;
  auto& form=third?bodyForm:ownForm;auto& seq=third?bodySequence:sequence;
  assert(form.data.groupFlags==TESIdleForm::eIFgf_groupSpecialIdle);
  selected.idleAnim=idle;selected.queuedIdleAnim=nullptr;
  selected.animSequence[form.data.groupFlags]=&seq;
  seq.lastScaledTime=.05f;Step();assert(s_horseWhistleGesture.seen&&!calls);
  BSAnimGroupSequence standing;
  SelectStandingIdle(selected,standing);
  assert(selected.animSequence[TESIdleForm::eIFgf_groupIdle]==&standing);
  assert(selected.animSequence[TESIdleForm::eIFgf_groupSpecialIdle]==&seq);
  seq.lastScaledTime=.66f;Step();assert(calls==1&&s_horseWhistleGesture.horseRefID);
  selected.queuedIdleAnim=&foreignIdle;
  seq.lastScaledTime=2;Step();assert(!s_horseWhistleGesture.horseRefID);
  assert(selected.animSequence[TESIdleForm::eIFgf_groupIdle]==&standing);
  assert(!selected.animSequence[TESIdleForm::eIFgf_groupSpecialIdle]);
  assert(selected.idleAnim==&foreignIdle&&!selected.queuedIdleAnim&&!s_whistleIdleStopping);
 }
 Reset();player.third=true;process.bodyData=&data;assert(!HorseMount::BeginWhistleIdle(&player,true));
 Reset();player.third=true;body.actor=nullptr;assert(!HorseMount::BeginWhistleIdle(&player,true));
 Reset();player.third=true;body.nSceneRoot=nullptr;assert(!HorseMount::BeginWhistleIdle(&player,true));
 Reset();player.third=true;body.idleAnim=&foreignIdle;assert(!HorseMount::BeginWhistleIdle(&player,true));
 puts("first/third whistle holster, cue, view-change cleanup, ownership and reentry passed");
}
'''

with TemporaryDirectory(prefix="horse-whistle-") as tmp:
    cpp, exe = Path(tmp) / "whistle.cpp", Path(tmp) / "whistle"
    cpp.write_text(actions + fixture + state + "HorseWhistleGesture s_horseWhistleGesture;\n"
                   + continuation + idle_code + production + tests)
    subprocess.run(["g++", "-std=c++17", "-O1", "-fsanitize=undefined", "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
