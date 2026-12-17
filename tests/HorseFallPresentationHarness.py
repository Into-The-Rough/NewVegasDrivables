"""exercise the production jump release and fall handover with native idle ownership."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/HorseMount.cpp").read_text()
main = (root / "Drivables.cpp").read_text()


def block(text, name):
    start = text.index(name)
    brace = text.index("{", start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


fixture = r'''
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include "drivables/HorseAction.h"
#include "drivables/HorseRearJump.h"
#include "drivables/HorseFall.h"
using UInt32=unsigned;using UInt8=unsigned char;
class Actor;
struct TESIdleForm {};
struct Idle {TESIdleForm* idleForm=nullptr;};
struct AnimData {
 Idle* idleAnim=nullptr;Idle* queuedIdleAnim=nullptr;unsigned stops=0;Actor* actor=nullptr;void* nSceneRoot=this; void* controllerMngr=this; unsigned byte0CD=0;
 void StopIdle(){++stops;idleAnim=queuedIdleAnim=nullptr;}
};
class Actor {public:unsigned refID=0;AnimData anim;bool IsActor(){return true;}};
using TESObjectREFR=Actor;
class PlayerCharacter:public Actor {public:static PlayerCharacter* GetSingleton(){return nullptr;}};
void Log(const char*,...){}
namespace Drivables::RideContinuation {
 struct Token{Actor* actor;AnimData* animation;};
 Token Capture(Actor* a,AnimData* d = nullptr){return {a,d};}
 bool Current(const Token&){return true;}
 struct PlayerToken {bool selected=false;unsigned vehicleID=0;};
 PlayerToken CapturePlayer(TESObjectREFR*){return {};}
 bool CurrentPlayer(const PlayerToken&){return true;}
}
namespace IdleCleanup {
 void StopForm(AnimData*data,TESIdleForm*form){if(!data)return;if((data->idleAnim&&data->idleAnim->idleForm==form)||(data->queuedIdleAnim&&data->queuedIdleAnim->idleForm==form))data->StopIdle();}
}
namespace HorsePivotNative {bool Stop(AnimData*data,TESIdleForm*form,TESIdleForm* = nullptr){IdleCleanup::StopForm(data,form);return true;}}
namespace HorseMount {
enum {kRear,kJumpCanter,kJumpGallop,kJumpSprint,kPivotLeft,kPivotRight,kRearJump,kActionCount,kNoClip};
struct Rider {
 bool active=true,seenActive=true,actionStopping=false,actionLaunched=false,jumpLaunchDue=false,pendingGrounded=false;
 unsigned riderRefID=1,horseRefID=2,actionClearFrames=0,pendingAction=kActionCount,currentClip=0;
 float actionStopElapsed=0,actionStopRetry=0;
 const char* actionStopReason=nullptr;void* current=nullptr;
 HorseAction::State action;HorseAction::PairStart actionPair;
 int pivotTrace=0;HorseRearJump::State rearJump;unsigned rearJumpGeneration=0,actionSerial=0;bool rearJumpSafe=false;
};
Rider s_player;
TESIdleForm forms[kActionCount*2],foreignForm;
TESIdleForm* s_actionRiderForms[kActionCount];TESIdleForm* s_actionHorseForms[kActionCount];
AnimData* BodyAnimData(Rider&,PlayerCharacter* player){return &player->anim;}
AnimData* HorseAnimData(Actor* horse){return &horse->anim;}
'''
paired = "static bool StopActionForms(" in source
production = (block(source, "struct PairContinuation") + ";\n"
    + block(source, "static PairContinuation CapturePair(") + "\n") if paired else ""
if "static PairContinuation CapturePair(Actor*" in source:
    production += block(source, "static PairContinuation CapturePair(Actor*") + "\n"
production += "\n".join(block(source, name) for name in (
    "static bool IsJumpAction(", "static void ClearCurrentActionState(",
    "static void ResetActionState(", "static bool FormOwned(",
    ("static bool StopActionForms(" if paired else "static void StopActionForms("), "bool ReleaseJumpForFall(",
    "bool JumpActionActive("))
start = main.index("\t\tauto fallSample = HorseFalls::Read(mount, controller);")
handover = main[start:main.index("\t\t//dev probe:", start)]
start = main.index("\t\tbool fallLoop = s_cfg.mountFallClips")
presentation = main[start:main.index("\t\tMountAnimation::Frame animation =", start)]
bridge = r'''
}
namespace HorseFalls {
 HorseFall::Sample sample;
 HorseFall::Sample Read(Actor*,void*){return sample;}
 HorseFall::Flight FlightFor(const HorseFall::Sample& s,float){return s.flight;}
}
struct {bool mountFallClips=true;} s_cfg;
struct Session {HorseFall::Presentation livingMountFallPresentation;} session;
Session* s_cur=&session;
HorseFall::LandingForecast forecast=HorseFall::kClear;
HorseFall::LandingForecast HorseLandingForecast(Actor*,PlayerCharacter*,const HorseFall::Sample&){return forecast;}
bool s_livingMountJumping=false,s_livingMountSawAirborne=false;
float s_livingMountJumpTime=0,s_hopperLaunchMS=0,s_jumpGrace=0;
UInt8* GetCharCtrl(Actor*){return nullptr;}
void Handover(PlayerCharacter* pc,Actor* mount){
 auto currentMount=[](){return true;};
 void* controller=nullptr;float dt=1/60.0f;
 HANDOVER
}
unsigned Present(){
 bool presentationAir=true,presentationGround=false;
 bool pairedJump=HorseMount::JumpActionActive(),falling=session.livingMountFallPresentation.falling;
 float s_livingMountLandTimer=0;
 struct {bool present;} jumpOutput{s_livingMountJumping};
 struct {unsigned animationGroup;} motion{LivingMount::kFastForwardGroup};
 PRESENTATION
 return presentedGroup;
}
'''.replace("HANDOVER", handover).replace("PRESENTATION", presentation)
tests = r'''
int main(){
 using namespace HorseMount;
 PlayerCharacter player;player.refID=1;Actor horse;horse.refID=2;
 for(unsigned i=0;i<kActionCount;++i){s_actionRiderForms[i]=&forms[i];s_actionHorseForms[i]=&forms[i+kActionCount];}
 for(unsigned action:{kJumpCanter,kJumpGallop,kJumpSprint,kRearJump}){
  s_player=Rider{};session={};s_player.action.id=action;s_player.action.started=true;
  s_player.action.elapsed=0.9f;s_player.jumpLaunchDue=true;s_player.pendingAction=kRear;
  s_livingMountJumping=true;s_livingMountSawAirborne=true;s_livingMountJumpTime=0.9f;
  s_hopperLaunchMS=4.5f;s_jumpGrace=0.2f;
  Idle riderIdle{s_actionRiderForms[action]},horseIdle{s_actionHorseForms[action]};
  player.anim={&riderIdle,nullptr,0};horse.anim={&horseIdle,nullptr,0,&horse};player.anim.actor=&player;
  HorseFalls::sample={};HorseFalls::sample.valid=true;HorseFalls::sample.state=HorseFall::kInAir;
  HorseFalls::sample.flight={0,1,2,0.8f,true,false};
  Handover(&player,&horse);assert(JumpActionActive() && player.anim.stops==0 && horse.anim.stops==0);
  assert(Present()!=LivingMount::kJumpLoopGroup);
  HorseFalls::sample.flight.falling=true;
  forecast=HorseFall::kSoon;
  Handover(&player,&horse);
  assert(JumpActionActive() && player.anim.stops==0 && horse.anim.stops==0);
  assert(Present()!=LivingMount::kJumpLoopGroup);
  forecast=HorseFall::kClear;session.livingMountFallPresentation.retry=0;
  Handover(&player,&horse);
  assert(!JumpActionActive() && !s_livingMountJumping && !s_player.jumpLaunchDue);
  assert(s_hopperLaunchMS==0 && s_jumpGrace==0 && s_player.pendingAction==kActionCount);
  assert(player.anim.stops==1 && horse.anim.stops==1 && s_player.currentClip==kNoClip);
  assert(Present()==LivingMount::kJumpLoopGroup);
  forecast=HorseFall::kSoon;
  Handover(&player,&horse);assert(player.anim.stops==1 && horse.anim.stops==1);
  assert(Present()==LivingMount::kJumpLoopGroup);
  s_cfg.mountFallClips=false;
  Handover(&player,&horse);assert(!session.livingMountFallPresentation.falling);
  s_cfg.mountFallClips=true;
 }
 s_player=Rider{};s_player.action.id=kRear;
 assert(!ReleaseJumpForFall(&player,&horse) && s_player.action.id==kRear);
 s_player.action.id=kJumpCanter;horse.refID=3;
 assert(!ReleaseJumpForFall(&player,&horse) && JumpActionActive());horse.refID=2;
 assert(!ReleaseJumpForFall(nullptr,&horse));assert(!ReleaseJumpForFall(&player,nullptr));
 Idle foreign{&foreignForm};player.anim={&foreign,nullptr,0,&player};horse.anim={&foreign,nullptr,0,&horse};
 assert(ReleaseJumpForFall(&player,&horse));
 assert(player.anim.stops==0 && horse.anim.stops==0 && player.anim.idleAnim==&foreign);
 std::puts("horse fall presentation: deep jumps release both owned idles, clear launch, present fall immediately, preserve foreign actions passed");
}
'''
with TemporaryDirectory() as folder:
    cpp = Path(folder) / "horse-fall-presentation.cpp"
    exe = Path(folder) / "horse-fall-presentation"
    cpp.write_text(fixture + production + bridge + tests)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-Wall", "-Wextra",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie",
                    "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
