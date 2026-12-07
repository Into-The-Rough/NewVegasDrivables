#!/usr/bin/env python3
"""Run the production rear handoff and owned sequence adapters against native boundaries."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
shared = (ROOT / "tests/HorsePairedStopContinuationHarness.py").read_text()
shared = shared[:shared.index("for old in [True,False]:")]
scope = {"__file__": str(ROOT / "tests/HorsePairedStopContinuationHarness.py")}
exec(compile(shared, scope["__file__"], "exec"), scope)
fixture = scope["make"](False)
fixture = fixture[:fixture.index("Signals signals=")]
source = (ROOT / "drivables/HorseMount.cpp").read_text()
block = scope["block"]
fixture += "\nnamespace HorseMount {\n" + block(source, "static bool TakeJumpLaunchRider(") + "\n}\n"
assert fixture.count("float lastScaledTime=0,beginKeyTime=0,endKeyTime=1;") == 1
fixture = fixture.replace(
    "float lastScaledTime=0,beginKeyTime=0,endKeyTime=1;",
    "float lastScaledTime=0,beginKeyTime=0,endKeyTime=1,weightedLastTime=0;",
)
fixture = fixture.replace(
    'void SetSequenceFrequency(BSAnimGroupSequence*,float){Event("sequence frequency");}',
    'void SetSequenceFrequency(BSAnimGroupSequence*s,float rate){s->frequency=rate;Event("sequence frequency");}',
)
fixture = fixture.replace(
    'void SetSequenceFrequency(const Rider&,AnimData*,float){Event("rider frequency");}',
    block(source, "static void SetSequenceFrequency(const Rider&"),
)
fixture = fixture.replace(
    "void UpdateGaitPhase(Rider&,BSAnimGroupSequence*,BSAnimGroupSequence*){Event(\"gait phase\");}",
    block(source, "static void UpdateGaitPhase("),
)
fixture = fixture.replace(
    '#include "drivables/HorsePivotTrace.h"',
    '''namespace HorseAnimClock{
bool BlendPhase(BSAnimGroupSequence*,float){return false;}
bool CarryPhase(BSAnimGroupSequence*s,float target){s->lastScaledTime=target;return true;}
}
namespace HorseAnimTrace{void Carry(float,float){}}
#include "drivables/HorsePivotTrace.h"''', 1,
)
fixture = fixture.replace("static bhkCharacterController c;return &c;", "return &testController;")
fixture = fixture.replace("namespace hkpCharacterState{", "bhkCharacterController testController;\nnamespace hkpCharacterState{")
fixture = fixture.replace(
    'Event(d->actor==&rider?"rider play":"horse play");',
    'Event(d->actor==&rider?"rider play":"horse play");if(playMutation==1)++Drivables::s_playerRideGeneration;'
    'if(playMutation==2)++HorseMount::s_player.actionSerial;'
    'if(playMutation==3)horseProcess.data=&replacementData;',
)
fixture = fixture.replace("void __fastcall NativePlay(", "unsigned playMutation=0;\nvoid __fastcall NativePlay(")
fixture += r'''
TESIdleForm readyRider,readyHorse,jumpRider,jumpHorse,swimRider,swimHorse;
Signals signals={LivingMount::kIdleGroup,1,false,true,true,false,true,false,0,0,false};
unsigned Count(const char*name){unsigned count=0;for(auto&e:events)if(e==name)++count;return count;}
void Setup() {
 Reset(2,0);playMutation=0;++s_playerRideGeneration;testController={};
 auto&r=s_player;r.current=&seat;r.currentClip=kIdle;r.swingHold=0;r.action={};
 r.rearJumpSafe=true;r.rearJumpGeneration=1;s_cur->cfg.mountRearJump=true;
 readyRider.refID=201;readyHorse.refID=202;jumpRider.refID=203;jumpHorse.refID=204;
 s_actionRiderForms[kRearJumpReady]=&readyRider;s_actionHorseForms[kRearJumpReady]=&readyHorse;
 s_actionRiderForms[kRearJump]=&jumpRider;s_actionHorseForms[kRearJump]=&jumpHorse;
 horseData.idleAnim=nullptr;horseData.queuedIdleAnim=nullptr;
 signals={LivingMount::kIdleGroup,1,false,true,true,false,true,false,0,0,false};
 signals.rearJumpSafe=true;
 events.clear();
}
void Owned(unsigned action,float time) {
 activeRider={s_actionRiderForms[action],&riderSequence,7};
 activeHorse={s_actionHorseForms[action],&horseSequence,7};
 riderData.idleAnim=&activeRider;horseData.idleAnim=&activeHorse;
 riderData.animSequence[7]=&riderSequence;horseData.animSequence[7]=&horseSequence;
 riderSequence.state=horseSequence.state=NiControllerSequence::kState_Animating;
 riderSequence.beginKeyTime=horseSequence.beginKeyTime=0;
 riderSequence.endKeyTime=horseSequence.endKeyTime=kActions[action].spec.duration;
 riderSequence.lastScaledTime=horseSequence.lastScaledTime=time;
}
void Ready() {
 Setup();assert(StartAction(s_player,&rider,&horse,kRearJumpReady,true));
 s_player.action.started=true;
 s_player.rearJump.sampled=true;s_player.rearJump.key=false;
 Owned(kRearJumpReady,19.0f/30.0f);events.clear();
}
void Admit(float dt) {
 signals.jumpHeld=true;UpdateRider(s_player,&rider,&horse,signals,dt);
 assert(s_player.action.id==kRearJumpReady&&s_player.actionStopping);
 assert(s_player.pendingAction==kRearJump&&s_player.actionStopElapsed==0);
 assert(Count("rider stop")==1&&Count("horse stop")==1);
 assert(!riderData.idleAnim&&!horseData.idleAnim);
}
int main() {
 for(float fps:{30.0f,60.0f,144.0f}) {
  Ready();float dt=1.0f/fps;Admit(dt);
  UpdateRider(s_player,&rider,&horse,signals,dt);
  assert(s_player.action.id==kRearJumpReady&&s_player.actionClearFrames==1);
  UpdateRider(s_player,&rider,&horse,signals,dt);
  assert(s_player.action.id==kRearJump&&!s_player.actionStopping);
  assert(Count("rider play")==1&&Count("horse play")==1);
  Owned(kRearJump,HorseRearJumpAssets::launchTime-.01f);
  UpdateAction(s_player,&rider,&horse,true,false,true,dt);
  assert(!TakeJumpLaunchRider(s_player));
  riderSequence.lastScaledTime=horseSequence.lastScaledTime=HorseRearJumpAssets::launchTime;
  UpdateAction(s_player,&rider,&horse,true,false,true,dt);
  assert(TakeJumpLaunchRider(s_player));assert(!TakeJumpLaunchRider(s_player));
  UpdateAction(s_player,&rider,&horse,true,false,true,dt);
  assert(!TakeJumpLaunchRider(s_player));
 }
 Ready();Admit(1.0f/30);UpdateActionStop(s_player,&rider,&horse,&riderData,&horseData,.04f);
 UpdateActionStop(s_player,&rider,&horse,&riderData,&horseData,.04f);
 assert(s_player.action.id!=kRearJump&&Count("rider play")==0);
 Ready();Admit(.01f);riderData.queuedIdleAnim=&queuedRider;
 UpdateActionStop(s_player,&rider,&horse,&riderData,&horseData,.01f);
 UpdateActionStop(s_player,&rider,&horse,&riderData,&horseData,.01f);
 assert(s_player.action.id!=kRearJump&&riderData.queuedIdleAnim==&queuedRider);
 Ready();signals.jumpHeld=true;horseSequence.lastScaledTime+=.03f;
 UpdateRider(s_player,&rider,&horse,signals,.01f);
 assert(!s_player.actionStopping&&s_player.pendingAction==kActionCount);
 Ready();signals.jumpHeld=true;horseSequence.lastScaledTime=0;
 UpdateRider(s_player,&rider,&horse,signals,.01f);
 assert(!s_player.actionStopping);
 Ready();signals.jumpHeld=true;s_player.rearJump.key=true;
 UpdateRider(s_player,&rider,&horse,signals,.01f);
 assert(!s_player.actionStopping);
 Ready();s_player.jumpLaunchDue=true;BeginActionStop(s_player,"test");
 assert(!s_player.jumpLaunchDue&&!TakeJumpLaunchRider(s_player));
 Setup();s_player.action.id=kRearJump;s_player.jumpLaunchDue=true;
 testController.chrContext.hkState=2;
 assert(!TakeJumpLaunchRider(s_player)&&!s_player.jumpLaunchDue);
 for(unsigned m:{1u,2u,3u}) {
  Setup();riderData.idleAnim=nullptr;playMutation=m;
  s_player.action.id=kRearJump;
  assert(!RequestActionPair(s_player,&riderData,&horseData,kRearJump));
  assert(Count("rider play")==1&&Count("horse play")==0);
 }
 Setup();horseData.queuedIdleAnim=&queuedHorse;
 assert(!StartAction(s_player,&rider,&horse,kRearJumpReady,true)&&events.empty());
 Setup();activeRider.idleForm=&foreign;
 assert(!StartAction(s_player,&rider,&horse,kRearJumpReady,true)&&events.empty());
 Setup();s_cur->cfg.mountRearJump=false;
 assert(!StartAction(s_player,&rider,&horse,kRearJumpReady,true)&&events.empty());
 Ready();s_player.jumpLaunchDue=true;signals.rearJumpSafe=false;
 UpdateRider(s_player,&rider,&horse,signals,.01f);
 assert(s_player.actionStopping&&!s_player.jumpLaunchDue);
 for(unsigned clip:{unsigned(kSoloSwimForward),unsigned(kSoloSwimIdle)}) {
  Setup();unsigned riderClip=clip==kSoloSwimForward?kSwimForward:kSwimIdle;
  swimRider.refID=301;swimHorse.refID=302;s_forms[riderClip]=&swimRider;s_soloForms[clip]=&swimHorse;
  s_player.currentClip=riderClip;s_player.current=&swimRider;s_player.seenActive=false;
  activeRider.idleForm=&swimRider;activeHorse.idleForm=&swimHorse;horseData.idleAnim=&activeHorse;
  riderSequence.endKeyTime=horseSequence.endKeyTime=1.06666667f;
  horseSequence.lastScaledTime=.4f;riderSequence.lastScaledTime=.05f;
  signals.swimClip=clip;signals.swimFrequency=clip==kSoloSwimForward?1.5f:1.0f;
  UpdateRider(s_player,&rider,&horse,signals,.016f);
  assert(riderSequence.frequency==signals.swimFrequency);
  assert(std::fabs(riderSequence.lastScaledTime-.4f)<.00001f);
  assert(Count("rider play")==0&&!s_player.carryPending);
 }
 Setup();swimRider.refID=301;swimHorse.refID=302;
 s_forms[kSwimForward]=&swimRider;s_soloForms[kSoloSwimForward]=&swimHorse;
 activeHorse.idleForm=&swimHorse;horseData.idleAnim=&activeHorse;
 signals.swimClip=kSoloSwimForward;signals.swimFrequency=1.5f;
 riderData.queuedIdleAnim=&queuedRider;
 UpdateRider(s_player,&rider,&horse,signals,.016f);
 assert(Count("rider play")==0&&riderData.queuedIdleAnim==&queuedRider);
 std::puts("rear/swim: production 30/60/144 Hz handoff, phase/launch/callback gates, owned solo phase/rate and foreign slots passed");
}
'''
with tempfile.TemporaryDirectory(prefix="horse-rear-jump-") as directory:
    directory = Path(directory)
    cpp = directory / "rear.cpp"
    cpp.write_text(fixture)
    for label, flags in [
        ("optimized", ["-O2"]),
        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]),
    ]:
        exe = directory / label
        subprocess.run(["g++", "-std=c++17", *flags, "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
