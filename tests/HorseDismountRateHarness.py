"""Exercise gait handoff against IDA's retained-slot and reusable-frequency contract."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
main = (root / "Drivables.cpp").read_text()
core = (root / "drivables/ActorAnimationApi.h").read_text()
module = (root / "drivables/MountAnimation.cpp").read_text()


def block(source, name):
    start = source.index(name)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include "drivables/LivingMount.h"
#define __thiscall
using UInt32 = unsigned;
struct NiControllerSequence {
 enum {kState_Inactive, kState_Animating, kState_EaseIn, kState_EaseOut};
};
struct BSAnimGroupSequence : NiControllerSequence {
 float frequency=1, lastScaledTime=0.6f, offset=-12;
 unsigned state=kState_Animating;
};
struct AnimData {
 enum {kSequence_Movement=1};
 BSAnimGroupSequence* animSequence[8]={};
 unsigned animGroupIDs[8]={};
 BSAnimGroupSequence* animSeq100=nullptr;
 unsigned blends=0;
 void BlendSequence(unsigned slot) {
  //0x496080 saves the outgoing movement, then clears its active slot.
  assert(slot==kSequence_Movement && animSequence[slot]);
  animSeq100=animSequence[slot];
  animSeq100->state=NiControllerSequence::kState_EaseOut;
  animSequence[slot]=nullptr;
  ++blends;
 }
};
enum {kAnimAction_None, kAnimAction_Force_Script_Anim=14};
struct BaseProcess {
 unsigned action=kAnimAction_Force_Script_Anim;
 unsigned GetCurrentAction(){return action;}
};
struct Actor {
 AnimData* data=nullptr;
 BaseProcess* baseProcess=nullptr;
 bool altered=false;
 void SetAltered(bool value){altered=value;}
};
namespace Drivables { unsigned char* GetVehicleAnimData(Actor* actor){return reinterpret_cast<unsigned char*>(actor->data);} }
void Queue(Actor* actor,unsigned action,void* sequence){
 assert(action==kAnimAction_None && !sequence);
 actor->baseProcess->action=action;
}
void QueueAnimAction(Actor* actor,int action,void* sequence){Queue(actor,unsigned(action),sequence);}
template<class... T> void Log(const char*,T...) {}
BSAnimGroupSequence replacement;
bool acceptGroup=true;
using UInt8=unsigned char;
#include "drivables/MountAnimation.h"
using namespace Drivables::MountAnimation;
struct Session { State mountAnimation; } session;
auto* s_cur=&session;
namespace MountAnimation=Drivables::MountAnimation;
bool Drivables::MountAnimation::Play(State&,Actor* actor,unsigned group){
 assert(group!=LivingMount::kIdleGroup);
 if(!actor->data || !acceptGroup)return false;
 //the native activation path keeps the sequence's existing frequency.
 actor->data->animSequence[1]=&replacement;
 replacement.state=NiControllerSequence::kState_EaseIn;
 return true;
}
'''
production = "\n".join((
    block(core, "inline void SetSequenceFrequency("),
    block(module, "void RestoreLivingMountAnimRates("),
    block(module, "bool Present("),
))
production = production.replace("void RestoreLivingMountAnimRates(", "void Drivables::RestoreLivingMountAnimRates(").replace("bool Present(", "bool Drivables::MountAnimation::Present(").replace("bool Play(", "bool Drivables::MountAnimation::Play(")
production += "\n" + block(main, "static bool PresentLivingMountAnim(")
tests = r'''
int main(){
 AnimData data; BaseProcess process; Actor horse{&data,&process};
 BSAnimGroupSequence walk,backward,foreign;
 data.animSequence[1]=&walk; walk.frequency=0.05f;
 data.animSequence[4]=&foreign; foreign.frequency=0.7f;
 assert(PresentLivingMountAnim(&horse,LivingMount::kIdleGroup));
 assert(!data.animSequence[1] && data.animSeq100==&walk);
 assert(walk.frequency==1 && data.blends==1);
 assert(walk.lastScaledTime==0.6f && walk.offset==-12);
 assert(process.action==kAnimAction_None && foreign.frequency==0.7f);
 //native AI can reuse this exact walk object after getting off.
 data.animSequence[1]=&walk; walk.state=NiControllerSequence::kState_Animating;
 assert(walk.frequency==1);
 //a horse special idle can have cleared movement before our idle edge.
 data.animSequence[1]=&backward; backward.frequency=0.05f;
 data.BlendSequence(1);
 process.action=7;
 assert(PresentLivingMountAnim(&horse,LivingMount::kIdleGroup));
 assert(backward.frequency==1 && process.action==7 && data.blends==2);
 //walk -> run -> dismount must also leave the cached walk usable.
 data.animSequence[1]=&walk; walk.frequency=0.17f;
 assert(PresentLivingMountAnim(&horse,LivingMount::kFastForwardGroup));
 assert(walk.frequency==1 && data.animSequence[1]==&replacement);
 SetSequenceFrequency(&replacement,1.23f);
 assert(PresentLivingMountAnim(&horse,LivingMount::kIdleGroup));
 assert(replacement.frequency==1 && walk.frequency==1);
 //native ease-in can refuse a gait switch; the caller still owns the rate.
 data.animSequence[1]=&walk; walk.frequency=0.2f; acceptGroup=false;
 assert(!PresentLivingMountAnim(&horse,LivingMount::kFastForwardGroup));
 SetSequenceFrequency(data.animSequence[1],0.2f);
 assert(walk.frequency==0.2f);
 assert(PresentLivingMountAnim(&horse,LivingMount::kIdleGroup));
 assert(walk.frequency==1);
 Drivables::RestoreLivingMountAnimRates(nullptr);
 assert(!PresentLivingMountAnim(nullptr,LivingMount::kIdleGroup));
 horse.data=nullptr;
 assert(!PresentLivingMountAnim(&horse,LivingMount::kIdleGroup));
 puts("horse gait handoff: retained slots, cached reuse, switch refusal, phase and foreign tracks PASS");
}
'''
with TemporaryDirectory() as temp:
    path = Path(temp) / "handoff.cpp"
    path.write_text(fixture + production + tests)
    exe = Path(temp) / "handoff"
    subprocess.run([
        "g++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
        "-I", str(root), str(path), "-o", str(exe),
    ], check=True)
    subprocess.run([str(exe)], check=True)
