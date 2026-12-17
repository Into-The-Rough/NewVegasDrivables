#!/usr/bin/env python3
"""Exercise the production HorseMount swing adapters at the native-idle boundaries."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/HorseMount.cpp").read_text()


def block(signature):
    start = source.index(signature)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


adapters = "\n".join(block(signature) for signature in [
    "\tstatic BSAnimGroupSequence* RiderSequence(",
    "\tstatic bool SequenceActive(",
    "\tstatic bool FormOwned(",
    "\tstruct PairContinuation",
    "\tstatic PairContinuation CapturePair(Actor*",
    "\tbool RequestSwing(",
    "\tDrivables::MountedMelee::PoseStatus ReadSwing(",
    "\tvoid ReleaseSwing(",
])
adapters = adapters.replace("\n\tstatic PairContinuation CapturePair", ";\n\tstatic PairContinuation CapturePair", 1)
start = source.index("\t\tif (r.player && r.swingReleasing && r.swingHold > 0)")
end = source.index("\n", source.index("\t\tif (r.swingHold > 0) return;", start))
service = source[start:end]
fixture = r"""
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include "drivables/MountedMeleeState.h"
using UInt8=uint8_t;using UInt32=uint32_t;
class Actor;
struct AnimData;
class BaseProcess {};
struct TESForm { UInt32 refID=0; bool actor=false; bool IsActor()const{return actor;} };
class TESObjectREFR:public TESForm {};
class Actor:public TESObjectREFR {};
class PlayerCharacter:public Actor {public:static PlayerCharacter*GetSingleton();};
struct TESIdleForm:TESForm {};
struct NiControllerSequence {
 enum {kState_Inactive,kState_Animating,kState_EaseIn,kState_TransDest,kState_EaseOut};
};
struct BSAnimGroupSequence:NiControllerSequence {
 unsigned state=kState_Animating;float lastScaledTime=0,beginKeyTime=0,endKeyTime=.8f;
};
struct AnimIdle {TESIdleForm*idleForm=nullptr;BSAnimGroupSequence*agSequence=nullptr;};
struct AnimData {Actor*actor=nullptr;AnimIdle*idleAnim=nullptr;AnimIdle*queuedIdleAnim=nullptr;void*nSceneRoot=this,*controllerMngr=this;unsigned byte0CD=0;};
#include "drivables/RideContinuation.h"
using Drivables::MountedMelee::PoseState;
PlayerCharacter player;Actor horse;
AnimData body,horseBody;AnimIdle idle,queue;BSAnimGroupSequence sequence;
unsigned riderGeneration=1,horseGeneration=1,rideGeneration=1,bodyReads=0,stops=0,serviceContinued=0;
bool admit=true,requestClears=false,stopClears=true;
std::function<void()>onRequest,onStop;
PlayerCharacter*PlayerCharacter::GetSingleton(){return &player;}
namespace Drivables {
TESForm*LookupForm(UInt32 id){return id==horse.refID?&horse:nullptr;}
namespace RideContinuation {
Token Capture(Actor*a,AnimData* data,bool){Token t;t.actor=a;t.animation=data;t.generation=a==&horse?horseGeneration:riderGeneration;return t;}
bool Current(const Token&t){return t.generation==(t.actor==&horse?horseGeneration:riderGeneration);}
PlayerToken CapturePlayer(TESObjectREFR*v){PlayerToken t;t.selected=true;t.vehicleID=horse.refID;t.vehicle=v;t.generation=rideGeneration;return t;}
bool CurrentPlayer(const PlayerToken&t){return t.vehicle==&horse&&t.generation==rideGeneration;}
}
}
namespace HorseAction {bool Active(unsigned state){return state!=0;}}
enum {kSwordRightForward=4,kSwordRightBackward,kSwordLeftForward,kSwordLeftBackward,kNoClip=255};
TESIdleForm forms[8],foreign;
TESIdleForm*s_forms[8];
struct Rider {
 bool player=true,active=true,swingReleasing=false,swingReleased=false,swingObserved=false,seenActive=false;
 float swingHold=0;UInt32 swingSerial=0,horseRefID=2;UInt8 currentClip=kNoClip;
 TESIdleForm*current=nullptr;unsigned action=0;
};
Rider s_player;
AnimData*BodyAnimData(Rider&,Actor*){++bodyReads;return &body;}
AnimData*HorseAnimData(TESObjectREFR*){return &horseBody;}
bool Request(Rider&r,AnimData*,UInt8 clip) {
 if(!admit)return false;
 r.current=s_forms[clip];r.currentClip=clip;
 if(onRequest)onRequest();
 return true;
}
namespace IdleCleanup {
void StopForm(AnimData*data,TESIdleForm*target) {
 ++stops;
 if(stopClears) {
  if(data->idleAnim&&data->idleAnim->idleForm==target)data->idleAnim=nullptr;
  if(data->queuedIdleAnim&&data->queuedIdleAnim->idleForm==target)data->queuedIdleAnim=nullptr;
 }
 if(onStop)onStop();
}
}
ADAPTERS
void Service(TESObjectREFR* horse = &::horse) {
 Rider&r=s_player;Actor*rider=&player;AnimData*animData=BodyAnimData(r,rider);
 SERVICE
 ++serviceContinued;
}
void Setup() {
 onRequest=onStop={};admit=true;stopClears=true;
 ++riderGeneration;++horseGeneration;++rideGeneration;
 player.refID=1;player.actor=true;horse.refID=2;horse.actor=true;
 s_player={};body={};idle={};queue={};sequence={};
 body.actor=&player;horseBody.actor=&horse;
 for(unsigned i=0;i<8;++i){forms[i].refID=100+i;s_forms[i]=&forms[i];}
 foreign.refID=999;bodyReads=stops=serviceContinued=0;
}
void Playing() {
 idle={s_player.current,&sequence};body.idleAnim=&idle;
 sequence.lastScaledTime=.2f;
}
int main() {
 Setup();assert(RequestSwing(&player,10,false,false));assert(s_player.currentClip==kSwordRightForward);
 assert(ReadSwing(10).state==PoseState::Pending&&!s_player.swingObserved);
 Playing();auto p=ReadSwing(10);assert(p.state==PoseState::Playing&&p.sequenceEpoch&&p.elapsed==.2f&&p.duration==.8f&&p.strikeTime==.4f);
 assert(!RequestSwing(&player,11,true,true));
 sequence.state=NiControllerSequence::kState_Inactive;sequence.lastScaledTime=.8f;
 assert(ReadSwing(10).state==PoseState::Playing);
 ReleaseSwing(10);assert(s_player.swingReleasing&&stops==1);
 assert(ReadSwing(10).state==PoseState::Released&&s_player.swingHold==0);
 assert(RequestSwing(&player,11,true,true)&&s_player.currentClip==kSwordLeftBackward);
 assert(ReadSwing(10).state==PoseState::Lost);
 Setup();RequestSwing(&player,10,false,true);Playing();ReadSwing(10);
 idle.idleForm=&foreign;assert(ReadSwing(10).state==PoseState::Lost);
 ReleaseSwing(10);assert(body.idleAnim==&idle&&idle.idleForm==&foreign);
 Service();assert(s_player.swingHold==0&&serviceContinued==1);
 Setup();RequestSwing(&player,10,false,false);Playing();ReadSwing(10);stopClears=false;
 ReleaseSwing(10);assert(ReadSwing(10).state==PoseState::Releasing);Service();assert(serviceContinued==0);
 stopClears=true;Service();assert(s_player.swingHold==0&&serviceContinued==1);
 Setup();RequestSwing(&player,10,false,false);Playing();ReleaseSwing(10);
 onStop=[] {++riderGeneration;};bodyReads=0;Service();
 assert(serviceContinued==0&&bodyReads==2);
 Setup();RequestSwing(&player,10,false,false);Playing();ReleaseSwing(10);
 onStop=[] {++horseGeneration;};bodyReads=0;Service();
 assert(serviceContinued==0&&bodyReads==2);
 Setup();RequestSwing(&player,10,false,false);Playing();ReleaseSwing(10);
 onStop=[] {++rideGeneration;};bodyReads=0;Service();
 assert(serviceContinued==0&&bodyReads==2);
 Setup();RequestSwing(&player,10,false,false);Playing();ReleaseSwing(10);
 onStop=[] {s_player.swingSerial=99;};bodyReads=0;Service();
 assert(serviceContinued==0&&bodyReads==2&&s_player.swingSerial==99);
 Setup();onRequest=[] {++riderGeneration;};
 assert(!RequestSwing(&player,10,false,false)&&s_player.swingHold==0&&s_player.swingSerial==0);
 Setup();onRequest=[] {++horseGeneration;};
 assert(!RequestSwing(&player,10,false,false)&&s_player.swingHold==0&&s_player.swingSerial==0);
 Setup();onRequest=[] {++rideGeneration;};
 assert(!RequestSwing(&player,10,false,false)&&s_player.swingHold==0&&s_player.swingSerial==0);
 Setup();admit=false;assert(!RequestSwing(&player,10,false,false)&&s_player.swingHold==0);
 Setup();s_forms[kSwordLeftBackward]=nullptr;assert(!RequestSwing(&player,10,true,true));
 Setup();s_player.action=1;assert(!RequestSwing(&player,10,false,false));
 Setup();RequestSwing(&player,10,false,false);Playing();
 sequence.lastScaledTime=std::numeric_limits<float>::quiet_NaN();
 Drivables::MountedMelee::SwingState state;state.serial=10;state.stage=Drivables::MountedMelee::Stage::AwaitingPose;
 assert(Drivables::MountedMelee::Advance(state,ReadSwing(10),.05f,false,false,true).invalid);
 Setup();RequestSwing(&player,10,false,false);Playing();ReadSwing(10);
 sequence.state=NiControllerSequence::kState_Inactive;sequence.lastScaledTime=.4f;
 assert(ReadSwing(10).state==PoseState::Lost);
 Setup();RequestSwing(&player,10,false,false);Playing();ReadSwing(10);
 queue.idleForm=&foreign;body.queuedIdleAnim=&queue;ReleaseSwing(10);
 assert(body.queuedIdleAnim==&queue&&queue.idleForm==&foreign);
 std::puts("mounted melee adapters: actual pose ownership, end phase, delayed release and callback invalidations passed");
}
"""
fixture = fixture.replace("ADAPTERS", adapters).replace("SERVICE", service)
with tempfile.TemporaryDirectory(prefix="mounted-melee-adapters-") as directory:
    directory = Path(directory)
    cpp = directory / "adapters.cpp"
    cpp.write_text(fixture)
    for label, flags in [
        ("optimized", ["-O2"]),
        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]),
    ]:
        exe = directory / label
        subprocess.run(["g++", "-std=c++17", *flags, "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
