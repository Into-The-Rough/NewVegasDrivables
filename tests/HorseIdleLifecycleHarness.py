"""exercise production ambient idle access against native cell/process lifecycle."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/HorseMount.cpp").read_text()


def block(name, source=source):
    start = source.index(name)
    end, depth = source.index("{", start) + 1, 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


fixture = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include "drivables/HorseIdlePolicy.h"
#include "drivables/HorseCampPolicy.h"
using UInt32=unsigned;using UInt8=unsigned char;
constexpr unsigned kFormType_TESCreature=36;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiNode {} node;
struct Actor;
struct TESForm {unsigned refID=0,typeID=0;bool actor=false,reference=false;bool IsActor(){return actor;}bool GetIsReference(){return reference;}};
struct TESObjectCELL {
 unsigned stage=6;unsigned checks=0;
 //native 0x450ff0 accepts only attached (6), not loading or detaching.
 bool IsAttached(){++checks;return stage==6;}
} cell;
struct TESObjectREFR:TESForm {
 bool deleted=false,disabled=false;TESObjectCELL* parentCell=&cell;
 TESForm* baseForm=nullptr;NiNode* root=&node;unsigned rootReads=0;
 bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}
 NiNode* GetRefNiNode(){++rootReads;return root;}
};
struct NiControllerSequence {enum {kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut,kState_TransSource,kState_TransDest};};
struct BSAnimGroupSequence:NiControllerSequence {unsigned state=kState_Animating;};
struct TESIdleForm {unsigned refID=0;} idleForms[8],foreignForm;
struct AnimIdle {TESIdleForm* idleForm=nullptr;BSAnimGroupSequence* agSequence=nullptr;unsigned unk08=1,unk10=0;};
unsigned plays=0,stops=0,builds=0,observations=0,animReads=0,moverReads=0;
std::function<void()> onPlay,onStop;
struct AnimData {
 void* controllerMngr=this;unsigned byte0CD=0;
 Actor* actor=nullptr;NiNode* nSceneRoot=&node;
 AnimIdle* idleAnim=nullptr;AnimIdle* queuedIdleAnim=nullptr;
 NiControllerSequence* animSequence[8]={};
 void BlendSequence(unsigned){}
 void PlayIdle(TESIdleForm* form){assert(form);++plays;if(onPlay)onPlay();}
 void StopIdle(){++stops;idleAnim=queuedIdleAnim=nullptr;if(onStop)onStop();}
};
struct BaseProcess {
 unsigned processLevel=0;AnimData* data=nullptr;bool interrupt=false;
 AnimData* GetAnimData(){++animReads;assert(processLevel==0 && cell.stage==6);return data;}
 bool GetInterruptPackage(){return interrupt;}
};
struct Mover {unsigned flags=0;unsigned GetMovementFlags(){++moverReads;return flags;}} mover;
struct Actor:TESObjectREFR {
 LIFE_STATES;unsigned lifeState=0;BaseProcess* baseProcess=nullptr;
 Mover* actorMover=&mover;NiVector3 position,rotation;
 bool dead=false,isInCombat=false,inWater=false,isSwimming=false,knocked=false,sitting=false;
 Actor* combatTarget=nullptr;
 bool GetDead(){return dead;}bool GetHasKnockedState(){return knocked;}bool GetSitSleepState(){return sitting;}
};
TESForm base;Actor horse;AnimData data;BaseProcess process;
namespace Drivables {
 namespace HorseOwnership {
  enum {kCommandFree,kCommandFollow,kCommandWait};
  unsigned command=kCommandFree;
  unsigned GetCommand(unsigned){return command;}
 }
 WAIT_STATE;
 std::map<UInt32,HorseWaitState> s_waitingHorses;
 WAIT_QUERY
 TESForm* LookupForm(unsigned id){return id==horse.refID ? &horse:nullptr;}
 bool HorsePettingActive(unsigned){return false;}
 namespace HorseSocial { bool busy=false;bool Busy(unsigned){return busy;} }
 namespace HorseCamp {
 bool managed=false,forage=false;
 float Delay(unsigned id,unsigned cycle,bool first){return HorseIdlePolicy::Delay(id,cycle,first);}
 std::uint8_t Select(unsigned id,unsigned cycle,std::uint8_t previous){return managed
  ?HorseCampPolicy::Select({3,3,3},cycle,previous,forage):HorseIdlePolicy::Select(id,cycle,previous);}
 }
 namespace HorseAppearance {bool IsBase(unsigned id){return id==base.refID;}}
 namespace HorseCrap {
  bool Busy(unsigned){return false;}
 }
 namespace HorseReactions {bool Busy(unsigned){return false;}}
 namespace HorseDroppings {void Observe(unsigned){++observations;}}
 namespace OrphanHorses {void Note(unsigned){}}
}
template<class T> T ThisCall(unsigned address,AnimData*,AnimIdle** queue){assert(address==0x498670);++stops;*queue=nullptr;return T{};}
template<class T> T ThisCall(unsigned address,AnimData* data,bool queue,bool instant){assert(address==0x498910&&!queue&&!instant);++stops;data->idleAnim=data->queuedIdleAnim;data->queuedIdleAnim=nullptr;if(onStop)onStop();}
namespace Drivables {namespace RideContinuation {struct Token{};Token Capture(Actor*,AnimData*,bool=false){return {};}bool Current(const Token&){return true;}}}
namespace IdleQueue {bool Live(AnimData*d,Actor*a){return d&&a&&d->actor==a&&!d->byte0CD&&d->nSceneRoot&&d->controllerMngr;}bool Available(AnimData*d,Actor*a){return Live(d,a)&&!d->queuedIdleAnim;}}
IDLE_CLEANUP;
void Log(const char*,...){}
namespace HorseMount {
constexpr unsigned kTetherClipCount=8,kTetherEat=4,kAutonomousHorseSlots=64;
struct Entry {const char* name;};
Entry kTetherEntries[8]={{"head"},{"look"},{"look opposite"},{"step"},{"eat"},{"drink"},{"hop"},{"sleep"}};
TESIdleForm* s_tetherForms[8];bool s_tetherBuildAttempted=false,s_tetherBuildOk=false;
bool s_autonomousFullLogged=false,s_autonomousUpdating=false;
bool BuildTetherForms(){++builds;s_tetherBuildAttempted=true;return true;}
bool AutonomousPriorityBusy(unsigned){return false;}
bool HorseWasMoving(Actor*){return false;}
float TetherIdleSeconds(unsigned){return 2;}
'''
command_source = (root / "drivables/HorseCommandRuntime.cpp").read_text()
fixture = fixture.replace("LIFE_STATES", block("enum LifeStates", (root / "nvse/GameObjects.h").read_text()))
fixture = fixture.replace("WAIT_STATE", block("struct HorseWaitState", command_source))
fixture = fixture.replace("IDLE_CLEANUP", block("namespace IdleCleanup", (root / "drivables/IdleCleanup.h").read_text()))
fixture = fixture.replace("WAIT_QUERY", block("bool HorseWaitOwnsRestraint(", command_source))
state = block("struct AutonomousHorse") + ";\n"
production = "\n".join(block(name) for name in (
    "static AnimData* HorseAnimData(", "static AnimData* AmbientHorseAnimData(", "static bool SequenceActive(",
    "static bool FormOwned(", "static BSAnimGroupSequence* FormSequence(",
    "bool TetherIdleActive(", "static bool IsTether(", "void StopTetherIdle(", "bool PlayTetherIdle(", "bool PlayFeedIdle(",
    "void ObserveAutonomousHorse(", "void ForgetAutonomous(",
    "static void FinishAutonomousIdle(", "static void SuspendAutonomousIdle(",
    "static bool AutonomousHorseEligible(", "void UpdateAutonomous(",
    "void ResetAutonomous("))
tests = r'''
}
using namespace HorseMount;
void fresh(){
 onPlay=onStop=nullptr;Drivables::HorseSocial::busy=false;
 Drivables::HorseCamp::managed=Drivables::HorseCamp::forage=false;
 Drivables::s_waitingHorses.clear();Drivables::HorseOwnership::command=Drivables::HorseOwnership::kCommandFree;
 plays=stops=builds=observations=animReads=moverReads=0;
 cell={};horse={};data={};process={};mover={};base={};
 base.refID=9;base.typeID=kFormType_TESCreature;
 horse.refID=42;horse.actor=horse.reference=true;horse.baseForm=&base;horse.baseProcess=&process;
 data.actor=&horse;process.data=&data;
 for(unsigned i=0;i<8;++i)s_tetherForms[i]=&idleForms[i];
 for(auto& state:s_autonomousHorses)state={};
 s_tetherBuildAttempted=s_tetherBuildOk=false;
 ObserveAutonomousHorse(horse.refID);
 assert(observations==1);
 auto& state=s_autonomousHorses[0];state.delay=0;state.stillSeconds=2;
}
int main(){
 //retained roots and pending retries cannot authorize reads during any nonattached stage.
 for(unsigned stage=0;stage<9;++stage){
  if(stage==6)continue;
  fresh();cell.stage=stage;process.data=reinterpret_cast<AnimData*>(1);
  auto& state=s_autonomousHorses[0];state.requested=true;state.haveTransform=true;
  state.clip=4;state.retry=0;state.elapsed=0.2f;
  UpdateAutonomous(0.1f);
  assert(state.refID==42 && !state.requested && !state.haveTransform && state.stillSeconds==0);
  assert(animReads==0 && moverReads==0 && builds==0 && plays==0 && stops==0);
  assert(!TetherIdleActive(&horse) && !PlayTetherIdle(&horse,4));StopTetherIdle(&horse);
  ResetAutonomous();assert(animReads==0 && horse.rootReads==0 && stops==0 && builds==0);
 }
 for(unsigned level=1;level<4;++level){
  fresh();process.processLevel=level;process.data=reinterpret_cast<AnimData*>(1);
  UpdateAutonomous(0.1f);assert(animReads==0 && moverReads==0 && plays==0 && builds==0);
 }
 fresh();horse.disabled=true;UpdateAutonomous(0.1f);assert(animReads==0 && plays==0);
 fresh();horse.parentCell=nullptr;UpdateAutonomous(0.1f);assert(animReads==0);
 fresh();horse.root=nullptr;UpdateAutonomous(0.1f);assert(animReads==0);
 fresh();horse.baseProcess=nullptr;UpdateAutonomous(0.1f);assert(animReads==0);
 fresh();data.actor=nullptr;UpdateAutonomous(0.1f);assert(plays==0 && moverReads==0);
 fresh();data.nSceneRoot=nullptr;UpdateAutonomous(0.1f);assert(plays==0 && moverReads==0);
 fresh();horse.deleted=true;UpdateAutonomous(0.1f);assert(animReads==0 && !s_autonomousHorses[0].refID);
 //an attached active horse starts normally; cell detach abandons ownership without stopping native slots.
 fresh();UpdateAutonomous(0.1f);assert(plays==1 && s_autonomousHorses[0].requested);
 cell.stage=7;UpdateAutonomous(0.1f);assert(plays==1 && stops==0 && !s_autonomousHorses[0].requested);
 cell.stage=6;UpdateAutonomous(0.1f);assert(plays==1);
 for(unsigned i=0;i<100 && plays==1;++i)UpdateAutonomous(0.1f);
 assert(plays==2 && s_autonomousHorses[0].requested);
 //world reset inside start/retry cannot repopulate state or recurse into the scheduler.
 fresh();onPlay=[](){unsigned before=plays;UpdateAutonomous(0.1f);assert(plays==before);ResetAutonomous();};
 UpdateAutonomous(0.1f);assert(plays==1 && !s_autonomousHorses[0].refID && !s_autonomousHorses[0].retry && !s_autonomousUpdating);
 fresh();auto& state=s_autonomousHorses[0];state.requested=true;state.clip=4;state.retry=0;
 onPlay=[](){ResetAutonomous();};UpdateAutonomous(0.1f);
 assert(plays==1 && !state.refID && state.retry==0);
 //native stop sees cleared scheduling state; reset during interruption cannot be overwritten.
 fresh();BSAnimGroupSequence sequence;AnimIdle owned{&idleForms[4],&sequence};
 data.idleAnim=&owned;state.requested=state.seen=true;state.clip=4;horse.isInCombat=true;
 onStop=[](){assert(!s_autonomousHorses[0].requested);ResetAutonomous();};
 UpdateAutonomous(0.1f);assert(stops==1 && !state.refID && state.delay==0);
 //foreign idles survive cleanup; the native queue-only release preserves a foreign active idle.
 fresh();AnimIdle foreign{&foreignForm,&sequence};data.idleAnim=&foreign;
 StopTetherIdle(&horse);assert(stops==0 && data.idleAnim==&foreign);
 data.queuedIdleAnim=&owned;StopTetherIdle(&horse);
 assert(stops==1 && data.idleAnim==&foreign && !data.queuedIdleAnim);
 fresh();data.idleAnim=&owned;data.queuedIdleAnim=&foreign;
 StopTetherIdle(&horse);assert(stops==1&&data.idleAnim==&foreign&&!data.queuedIdleAnim);
 fresh();Drivables::HorseSocial::busy=true;UpdateAutonomous(.1f);assert(plays==0);
 //wait holds position while permitting ambient gestures; unrelated restraints never qualify.
 fresh();horse.lifeState=Actor::kLifeState_Restrained;
 Drivables::HorseOwnership::command=Drivables::HorseOwnership::kCommandWait;
 Drivables::s_waitingHorses[42].ownsRestraint=true;
 UpdateAutonomous(.1f);assert(plays==1 && horse.lifeState==Actor::kLifeState_Restrained);
 fresh();horse.lifeState=Actor::kLifeState_Restrained;
 Drivables::HorseOwnership::command=Drivables::HorseOwnership::kCommandWait;
 Drivables::s_waitingHorses[42].ownsRestraint=true;
 Drivables::HorseCamp::managed=Drivables::HorseCamp::forage=true;
 unsigned eatCycle=0;
 while(eatCycle<64 && HorseCampPolicy::Select({3,3,3},eatCycle,HorseIdlePolicy::kNoClip,true)!=HorseIdlePolicy::kEat)++eatCycle;
 assert(eatCycle<64);state.cycle=eatCycle;UpdateAutonomous(.1f);
 assert(plays==1 && state.clip==HorseIdlePolicy::kEat && horse.lifeState==Actor::kLifeState_Restrained);
 fresh();horse.lifeState=Actor::kLifeState_Restrained;
 Drivables::HorseOwnership::command=Drivables::HorseOwnership::kCommandWait;
 Drivables::s_waitingHorses[42].ownsRestraint=true;
 Drivables::HorseCamp::managed=true;state.cycle=eatCycle;UpdateAutonomous(.1f);
 assert(plays==1 && state.clip<HorseIdlePolicy::kEat && horse.lifeState==Actor::kLifeState_Restrained);
 fresh();horse.lifeState=Actor::kLifeState_Restrained;UpdateAutonomous(.1f);assert(plays==0);
 fresh();horse.lifeState=Actor::kLifeState_Restrained;
 Drivables::HorseOwnership::command=Drivables::HorseOwnership::kCommandWait;
 Drivables::s_waitingHorses[42].ownsRestraint=false;UpdateAutonomous(.1f);assert(plays==0);
 fresh();horse.lifeState=Actor::kLifeState_Restrained;
 Drivables::s_waitingHorses[42].ownsRestraint=true;UpdateAutonomous(.1f);assert(plays==0);
 fresh();horse.lifeState=Actor::kLifeState_Restrained;
 Drivables::HorseOwnership::command=Drivables::HorseOwnership::kCommandWait;
 Drivables::s_waitingHorses[99].ownsRestraint=true;UpdateAutonomous(.1f);assert(plays==0);
 for(unsigned reason=0;reason<5;++reason){
  fresh();horse.lifeState=Actor::kLifeState_Restrained;
  Drivables::HorseOwnership::command=Drivables::HorseOwnership::kCommandWait;
  Drivables::s_waitingHorses[42].ownsRestraint=true;
  if(reason==0)horse.isInCombat=true;
  if(reason==1)process.interrupt=true;
  if(reason==2)mover.flags=1;
  if(reason==3)Drivables::HorseSocial::busy=true;
  if(reason==4)data.idleAnim=&foreign;
  UpdateAutonomous(.1f);assert(plays==0 && horse.lifeState==Actor::kLifeState_Restrained);
 }
 for(unsigned life=Actor::kLifeState_Dying;life<Actor::kLifeState_Restrained;++life){
  fresh();horse.lifeState=life;
  Drivables::HorseOwnership::command=Drivables::HorseOwnership::kCommandWait;
  Drivables::s_waitingHorses[42].ownsRestraint=true;UpdateAutonomous(.1f);assert(plays==0);
 }
 fresh();horse.lifeState=Actor::kLifeState_Restrained;
 Drivables::HorseOwnership::command=Drivables::HorseOwnership::kCommandWait;
 Drivables::s_waitingHorses[42].ownsRestraint=true;UpdateAutonomous(.1f);assert(plays==1);
 owned.idleForm=s_tetherForms[state.clip];data.idleAnim=&owned;
 Drivables::s_waitingHorses.clear();UpdateAutonomous(.1f);
 assert(stops==1 && !state.requested && horse.lifeState==Actor::kLifeState_Restrained);
 fresh();foreign.idleForm=nullptr;data.idleAnim=&foreign;
 for(auto& form:s_tetherForms)form=nullptr;
 StopTetherIdle(&horse);assert(stops==0 && data.idleAnim==&foreign);
 //direct tether playback reacquires the actor after stopping an inactive owned sequence.
 fresh();sequence.state=NiControllerSequence::kState_Inactive;data.idleAnim=&owned;
 onStop=[](){cell.stage=7;};assert(!PlayTetherIdle(&horse,4) && stops==1 && plays==0);
 fresh();AnimIdle later{&idleForms[4],nullptr};AnimIdle earlier{&idleForms[0],&sequence};
 data.idleAnim=&earlier;data.queuedIdleAnim=&later;
 assert(TetherIdleActive(&horse)&&!PlayTetherIdle(&horse,1)&&!plays);
 for(unsigned change=0;change<4;++change){
  fresh();sequence.state=NiControllerSequence::kState_Animating;data.idleAnim=&owned;AnimData replacement;replacement.actor=&horse;
  onStop=[&](){if(change==0)process.data=&replacement;if(change==1)data.nSceneRoot=nullptr;
   if(change==2)data.controllerMngr=&replacement;
   if(change==3)data.queuedIdleAnim=&foreign;};
  assert(!PlayFeedIdle(&horse)&&stops==1&&!plays);
  if(change==3)assert(data.queuedIdleAnim==&foreign);
 }
 fresh();assert(PlayFeedIdle(&horse)&&plays==1);
 //droppings now own their scheduler; every observation is forwarded, even an existing horse.
 fresh();ObserveAutonomousHorse(42);assert(observations==2 && s_autonomousHorses[0].refID==42);
 //registry pressure can reclaim an inactive retained-3d entry.
 fresh();for(unsigned i=0;i<kAutonomousHorseSlots;++i)s_autonomousHorses[i].refID=42;
 cell.stage=7;ObserveAutonomousHorse(99);assert(s_autonomousHorses[0].refID==99 && animReads==0);
 fresh();UpdateAutonomous(NAN);UpdateAutonomous(0);assert(plays==0 && animReads==0);
 std::puts("horse idle lifecycle: attached-cell gate, owned Wait restraint, interruption, process levels, retry suspension, resume, foreign ownership and callback reset passed");
}
'''
with TemporaryDirectory() as folder:
    cpp = Path(folder) / "horse-idle-lifecycle.cpp"
    exe = Path(folder) / "horse-idle-lifecycle"
    cpp.write_text(fixture + state + "AutonomousHorse s_autonomousHorses[kAutonomousHorseSlots];\n" + production + tests)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-Wall", "-Wextra",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                    "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
