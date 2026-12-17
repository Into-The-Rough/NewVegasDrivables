"""exercise production walk transitions against asynchronous native idle ownership."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from SuspensionFixtureSchema import legacy_bank_schema

root = Path(__file__).resolve().parents[1]
main = (root / "Drivables.cpp").read_text()
main = legacy_bank_schema(main, ('planarMotion',))
horse = (root / "drivables/HorseMount.cpp").read_text()
header = (root / "drivables/HorseMount.h").read_text()


def block(source, name):
    start = source.index(name)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


solo = (root / "drivables/MountSolo.cpp").read_text()
start = solo.index("\t\tif (state.livingMountSolo != 0xFF) {")
transition = solo[start:solo.index("\t\treturn sweepYaw;", start)]
import re
transition = re.sub(r"state\.(livingMount\w+)", r"s_\1", transition)
for before, after in {"motion.speed": "s_speed", "motion.heading": "s_heading", "motion.yawRate": "s_livingMountYawRate", "motion.running": "s_livingMountRunning", "input.mountPhase": "s_mountPhase", "input.currentGroup": "s_curAnimGroup", "input.locomotionGroup": "s_livingMountLocomotionGroup", "input.swimming": "s_livingMountSwimming", "input.jumping": "s_livingMountJumping", "input.panic": "s_livingMountPanic", "config.": "s_cfg."}.items():
    transition = transition.replace(before, after)
transition = transition.replace("input.", "")
transition = transition.replace("return sweepYaw;", "return {};")
start = main.index("\t\tif ((actionLocked && !actionCoasts)", main.index("static void UpdateLivingMount("))
command_override = main[start:main.index("\t\t//the bolt:", start)]
if 'MountMotion::CapWalkStart(' in main:
    motion = (root / 'drivables/MountMotion.cpp').read_text()
    start_limit = block(motion, 'if (starting && timer > 0')
    start_limit = start_limit.replace('starting', '(s_livingMountSolo == HorseMount::kSoloWalkStart)')
    start_limit = start_limit.replace('timer', 's_livingMountSoloTimer').replace('config.', 's_cfg.')
else:
    start_limit = block(main, "if (s_livingMountSolo == HorseMount::kSoloWalkStart && s_livingMountSoloTimer > 0")
animation = (root / "drivables/MountAnimation.cpp").read_text()
start = animation.index("\t\tif (input.solo != 0xFF) presentedGroup")
presentation = animation[start:animation.index("\t\tstatic UInt8 s_deferredGroup", start)]
for before, after in {"input.soloHold": "s_livingMountSoloHold", "input.solo": "s_livingMountSolo", "input.actionLocked": "actionLocked", "input.swimming": "s_livingMountSwimming", "input.speed": "s_speed", "animationSpeed": "s_cfg.animSpeedBase", "currentGroup": "s_curAnimGroup"}.items():
    presentation = presentation.replace(before, after)
settle = block(main, "if (IsMountWalkEndClip(s_livingMountSolo) && std::fabs(s_speed) <= 0.5f)")

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include "drivables/LivingMount.h"
using UInt8=unsigned char;using UInt32=unsigned;
struct TESIdleForm {unsigned refID=0;} forms[32];
struct NiControllerSequence {};
struct BSAnimGroupSequence:NiControllerSequence {float beginKeyTime=0.2f,endKeyTime=1.2f,lastScaledTime=0.8f;};
struct AnimIdle {TESIdleForm* idleForm;BSAnimGroupSequence* agSequence=nullptr;unsigned unk08=1,unk10=0;};
AnimIdle owned{&forms[0]},queued{&forms[1]},foreign{&forms[31]};
bool refuseEaseIn=false;unsigned stops=0,queueReleases=0,plays=0;
class Actor;
struct AnimData {
 void* controllerMngr=this;unsigned byte0CD=0;void* nSceneRoot=this;
 enum {kSequence_Movement=1};
 Actor* actor=nullptr;AnimIdle *idleAnim=nullptr,*queuedIdleAnim=nullptr;
 BSAnimGroupSequence* animSequence[8]={};
 void BlendSequence(unsigned){}
 void StopIdle(){
  ++stops;if(refuseEaseIn&&idleAnim)return;
  assert(queuedIdleAnim!=&foreign);idleAnim=queuedIdleAnim=nullptr;
 }
} data;
struct TESObjectREFR {};
class Actor:public TESObjectREFR {} actor;
struct Player:Actor {struct {float z=0;} rotation;} player;
#include "drivables/RideContinuation.h"
namespace Drivables::RideContinuation {
Token Capture(Actor*,AnimData*,bool){return {};}
bool Current(const Token&){return true;}
}
namespace RideContinuation=Drivables::RideContinuation;
AnimData* HorseAnimData(TESObjectREFR* horse){return horse?&data:nullptr;}
void* GetVehicleAnimData(TESObjectREFR* horse){return HorseAnimData(horse);}
bool SequenceActive(BSAnimGroupSequence*){return true;}
template<class T> T ThisCall(unsigned address,AnimData*,AnimIdle** slot){
 assert(address==0x498670&&*slot!=&foreign);++queueReleases;*slot=nullptr;return T{};
}
template<class T> T ThisCall(unsigned address,AnimData* d,bool clear,bool immediate){
 assert(address==0x498910&&!clear&&!immediate);++stops;
 if(refuseEaseIn&&d->idleAnim)return;
 d->idleAnim=d->queuedIdleAnim;d->queuedIdleAnim=nullptr;
}
IDLE_CLEANUP;
namespace Drivables {struct Config {float mountHornSeconds=0,mountHornRunSeconds=0;};}
namespace HorseMount {
ENUMS;
SIGNALS;
ENTRIES;
TESIdleForm* s_soloForms[kSoloClipCount]={};
HORN_FORMS
IS_SOLO
float SoloClipSeconds(unsigned clip,const Drivables::Config* profile=nullptr);
STOP
ACTIVE
SECONDS
SWEEP
NAME
bool PivotActive(){return false;}
void HoldSoloClipRate(TESObjectREFR*,unsigned,float){}
bool PlaySoloClip(TESObjectREFR* horse,unsigned clip){
 if(SoloClipActive(horse))return false;
 ++plays;queued.idleForm=s_soloForms[clip];data.queuedIdleAnim=&queued;return true;
}
}
MOVING_TURN
IS_END
bool IsMountKickClip(UInt8){return false;}
bool IsMountStandClip(UInt8 clip){return clip==HorseMount::kSoloMountHorn;}
bool IsMountHornClip(UInt8 clip){return clip==HorseMount::kSoloMountHorn||clip==HorseMount::kSoloMountHornRun;}
void DeliverMountKick(TESObjectREFR*,Player*,bool){assert(false);}
const char* LivingMountSlotText(TESObjectREFR*){return "fixture";}
void Log(const char*,...){}
struct Config {bool mountTransitions=true;float mountRunAnimSpeed=216.7685f,animSpeedBase=91.875f,mountHornStrikeAt=0,mountHornRunStrikeAt=0;bool mountHornStrikeFront=true;} s_cfg;
UInt8 s_livingMountSolo=0xFF,s_livingMountSoloHold=0,s_curAnimGroup=3,s_livingMountLocomotionGroup=3;
float s_livingMountSoloLength=0,s_livingMountSoloTimer=0,s_livingMountSoloFrequency=1,s_livingMountSoloRate=0;
bool s_livingMountSoloSweepReleased=false;
float s_livingMountSoloCooldown=0,s_livingMountSinceOverlay=0,s_livingMountYawRate=0,s_livingMountPanic=0;
float s_speed=90,s_heading=0;unsigned s_mountPhase=0;
bool s_livingMountJumping=false,s_livingMountSwimming=false,s_livingMountRunning=false,s_livingMountSoloStruck=false;
const char* s_livingMountLastOverlay=nullptr;
HorseMount::Signals Frame(LivingMount::Input command,float dt=0.01f){
 auto* mount=&actor;auto* pc=&player;
 float sweepYaw=0,walkTop=122.5f,steer=command.steer;
 bool actionLocked=false,actionCoasts=false,patActive=false,onGround=true,inAir=false,rearReady=false,viewSteer=false;
 float viewYaw=0;
 TRANSITION
 COMMAND
 START_LIMIT
 LivingMount::Params params={708.75f,91.875f,183.75f,60,216.7685f,140,708.75f,620,336,260,84.375f,.8f,.5f,.55f,507.2f,420};
 LivingMount::State state={s_speed};
 auto motion=LivingMount::Step(state,params,command,91.875f,dt);s_speed=state.speed;
 unsigned presentedGroup=motion.animationGroup;
 float presentedFrequency=motion.animationFrequency;
 PRESENTATION
 HorseMount::Signals horseSignals={presentedGroup,presentedFrequency};
 SETTLE
 return horseSignals;
}
void Reset(){
 data={};data.actor=&actor;refuseEaseIn=false;stops=queueReleases=plays=0;
 s_speed=90;s_livingMountSolo=0xFF;s_livingMountSoloCooldown=0;
 s_livingMountYawRate=s_livingMountPanic=0;
 for(unsigned i=0;i<HorseMount::kSoloClipCount;++i)HorseMount::s_soloForms[i]=&forms[i];
}
int main(){
 Reset();data.idleAnim=&owned;data.queuedIdleAnim=&foreign;refuseEaseIn=true;
 assert(!HorseMount::StopSoloClip(&actor)&&data.queuedIdleAnim==&foreign);
 refuseEaseIn=false;assert(HorseMount::StopSoloClip(&actor)&&data.idleAnim==&foreign);
 assert(!data.queuedIdleAnim&&stops==2);
 Reset();data.idleAnim=&foreign;data.queuedIdleAnim=&queued;
 assert(HorseMount::StopSoloClip(&actor)&&data.idleAnim==&foreign&&queueReleases==1&&stops==0);
 Reset();data.idleAnim=&owned;data.queuedIdleAnim=&queued;
 assert(HorseMount::StopSoloClip(&actor)&&!data.idleAnim&&!data.queuedIdleAnim&&queueReleases==1);
 Reset();data.idleAnim=&foreign;data.queuedIdleAnim=&foreign;
 assert(HorseMount::StopSoloClip(&actor)&&stops==0&&queueReleases==0);
 assert(HorseMount::StopSoloClip(nullptr));

 Reset();BSAnimGroupSequence stride;data.animSequence[1]=&stride;
 stride.lastScaledTime=0.6f;Frame({});assert(s_livingMountSolo==HorseMount::kSoloWalkEndLeft);
 Reset();data.animSequence[1]=&stride;stride.lastScaledTime=0.8f;Frame({});
 assert(s_livingMountSolo==HorseMount::kSoloWalkEndRight&&s_speed<90);
 data.idleAnim=data.queuedIdleAnim;data.queuedIdleAnim=nullptr;
 for(int i=0;i<60;++i){
  auto signal=Frame({});
  if(s_speed==0)assert(signal.animationGroup==LivingMount::kIdleGroup&&signal.animationFrequency==1);
 }
 assert(s_speed==0&&s_livingMountSolo!=0xFF);
 for(int i=0;i<60;++i)Frame({});
 assert(s_livingMountSolo==0xFF&&plays==1);

 Reset();Frame({});data.idleAnim=data.queuedIdleAnim;data.queuedIdleAnim=nullptr;
 refuseEaseIn=true;float speed=s_speed;Frame({1});
 assert(s_speed>speed&&s_livingMountSoloTimer==0&&s_livingMountSolo!=0xFF);
 refuseEaseIn=false;Frame({});assert(s_livingMountSolo==0xFF&&stops==2);
 Reset();Frame({});speed=s_speed;Frame({0,0,1});
 assert(s_speed<speed-4&&s_livingMountSolo==0xFF&&queueReleases==1);
 Reset();s_speed=-90;Frame({});assert(plays==0);
 Reset();Frame({0,0,1});assert(plays==0);
 Reset();s_livingMountYawRate=10;Frame({});assert(plays==0);
 Reset();Frame({0,0,0,1});assert(plays==0);
 Reset();s_livingMountPanic=1;Frame({});assert(plays==0);
 Reset();s_speed=0;Frame({1,0,0,0,true});assert(plays==0&&s_speed>0);
 Reset();s_speed=0;Frame({1});assert(s_livingMountSolo==HorseMount::kSoloWalkStart);
 Frame({});assert(s_livingMountSolo==0xFF);
 std::puts("walk transitions: immediate slowdown/braking, input cancellation, native ease-in retry, foreign ownership, stride side and rider idle PASS");
}
'''
entries = block(horse, "struct SoloEntry") + ";\n" + block(horse, "static const SoloEntry kSoloEntries")
replacements = {
    "ENUMS": block(header, "enum SoloClip"),
    "SIGNALS": block(header, "struct Signals"),
    "ENTRIES": entries,
    "IDLE_CLEANUP": block((root / "drivables/IdleCleanup.h").read_text(), "namespace IdleCleanup"),
    "HORN_FORMS": horse[horse.index("\tstruct HornForm"):horse.index("\tstatic UInt32 s_hornFormCount")] + "static UInt32 s_hornFormCount = 0;\n"
        + horse[horse.index("\tconstexpr UInt32 kSoloFormSlots"):horse.index("\tbool SoloClipActive(")],
    "IS_SOLO": block(horse, "static bool IsSolo("),
    "STOP": block(horse, "bool StopSoloClip("),
    "ACTIVE": block(horse, "bool SoloClipActive("),
    "SECONDS": block(horse, "float SoloClipSeconds("),
    "SWEEP": block(horse, "float SoloClipSweepDegrees("),
    "NAME": block(horse, "const char* SoloClipName("),
    "MOVING_TURN": block((root / "drivables/MountSolo.h").read_text(), "inline bool IsMountMovingTurn("),
    "IS_END": block((root / "drivables/MountSolo.h").read_text(), "inline bool IsMountWalkEndClip("),
    "TRANSITION": transition,
    "COMMAND": command_override,
    "START_LIMIT": start_limit,
    "PRESENTATION": presentation,
    "SETTLE": settle,
}
for key, value in replacements.items():
    fixture = fixture.replace(key, value)
with TemporaryDirectory() as temp:
    path = Path(temp) / "walk.cpp"
    path.write_text(fixture)
    exe = Path(temp) / "walk"
    subprocess.run(["g++", "-std=c++17", "-I", str(root), str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
