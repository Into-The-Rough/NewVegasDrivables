"""exercise horse group activation with the native NPC easing gate and clip timing."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
main = (root / "Drivables.cpp").read_text()
core = (root / "drivables/ActorAnimationApi.h").read_text()
module = (root / "drivables/MountAnimation.cpp").read_text()

assert "LivingMount::MeaningfulAir(presentationAir, falling" in main
assert "LivingMount::WantsFallLoop(" in main


def block(text, name):
    start = text.index(name)
    end, depth = text.index("{", start) + 1, 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "drivables/LivingMount.h"
#define __thiscall
using UInt16=unsigned short;using UInt32=unsigned;
constexpr unsigned _TRUNCATE=~0u;
template<unsigned N> void strncpy_s(char (&out)[N],const char* in,unsigned){std::snprintf(out,N,"%s",in);}
struct NiControllerSequence {
 enum {kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut,kState_TransSource,kState_TransDest};
 enum {kCycle_Loop,kCycle_Reverse,kCycle_Clamp};
};
struct BSAnimGroupSequence:NiControllerSequence {
 unsigned state=kState_Inactive,cycleType=kCycle_Loop;
 float frequency=1,beginKeyTime=0,endKeyTime=1,lastScaledTime=0,offset=0;
 const char* sequenceName="clip";
};
struct AnimData {
 enum {kSequence_Movement=1};
 float timePassed=12;
 BSAnimGroupSequence* animSequence[8]={};BSAnimGroupSequence* animSeq100=nullptr;
 unsigned animGroupIDs[8]={},blends=0;
 void BlendSequence(unsigned slot){
  if(!animSequence[slot])return;
  assert(slot==1);++blends;animSeq100=animSequence[slot];
  animSeq100->state=NiControllerSequence::kState_EaseOut;
  animSequence[slot]=nullptr;animGroupIDs[slot]=255;
 }
};
enum {kAnimAction_None,kAnimAction_Force_Script_Anim=14};
struct BaseProcess {unsigned action=14;unsigned GetCurrentAction(){return action;}};
struct Form {unsigned refID=42;} base;
struct Actor {
 Form* baseForm=&base;AnimData* data=nullptr;BaseProcess* baseProcess=nullptr;bool altered=false;
 void SetAltered(bool value){altered=value;}
};
struct Config {bool creatureAnims=true,livingMount=true,mountRiderPhaseCarry=true;} profile;
Config* ProfileForForm(unsigned){return &profile;}
namespace Drivables { unsigned char* GetVehicleAnimData(Actor* actor){return reinterpret_cast<unsigned char*>(actor->data);} }
struct BGSSaveLoadGame {static BGSSaveLoadGame* GetSingleton(){static BGSSaveLoadGame singleton;return &singleton;}};
void ThisCall(unsigned address,BGSSaveLoadGame*,Actor*,unsigned flag,unsigned zero){assert(address==0x84A690 && flag==0x10000000 && zero==0);}
void Queue(Actor* actor,unsigned action,void*){actor->baseProcess->action=action;}
unsigned short Variant(Actor*,unsigned group,unsigned a,unsigned b,AnimData*){assert(a==0&&b==0);return group;}
BSAnimGroupSequence clips[256];unsigned requests=0,refusals=0;
bool missing=false;
void* NativePlay(AnimData* d,unsigned group,unsigned mode,unsigned a,unsigned b){
 assert(mode==1&&a==~0u&&b==~0u);++requests;
 auto* old=d->animSequence[1];
 //0x4949a0 refuses an NPC movement replacement while the outgoing sequence eases.
 if(old && old->state!=NiControllerSequence::kState_Animating && old->state!=NiControllerSequence::kState_Inactive){++refusals;return nullptr;}
 if(missing)return nullptr;
 auto* next=&clips[group];
 next->lastScaledTime=0;next->offset=-12;next->state=NiControllerSequence::kState_EaseIn;
 d->animSequence[1]=next;d->animGroupIDs[1]=group;
 //native calls can change the outgoing sequence: callers must snapshot before dispatch.
 if(old && old!=next)old->endKeyTime=123;
 return next;
}
const auto kAddr_GetGroupIDVariant=reinterpret_cast<std::uintptr_t>(&Variant);
const auto kAddr_AnimDataPlayGroup=reinterpret_cast<std::uintptr_t>(&NativePlay);
void QueueAnimAction(Actor* actor,int action,void* sequence){Queue(actor,unsigned(action),sequence);}
using UInt8=unsigned char;
#include "drivables/MountAnimation.h"
using namespace Drivables::MountAnimation;
struct Session { State mountAnimation; } session;
auto* s_cur=&session;
namespace MountAnimation=Drivables::MountAnimation;
#define s_livingMountCarryPending session.mountAnimation.livingMountCarryPending
#define s_livingMountCarryPhase session.mountAnimation.livingMountCarryPhase
#define s_livingMountCarryClock session.mountAnimation.livingMountCarryClock
void Log(const char*,...){}
'''
production = "\n".join(block(text, name) for text, name in (
    (core, "inline void SetSequenceFrequency("),
    (module, "bool Play("),
    (module, "void RestoreLivingMountAnimRates("),
    (module, "bool Present(")))
production = production.replace("void RestoreLivingMountAnimRates(", "void Drivables::RestoreLivingMountAnimRates(").replace("bool Present(", "bool Drivables::MountAnimation::Present(").replace("bool Play(", "bool Drivables::MountAnimation::Play(")
if 'RideContinuation::Capture' in production:
    fixture += r'''
#include "drivables/RideContinuation.h"
namespace Drivables::RideContinuation {
Token Capture(Actor*,AnimData*,bool){return {};}
bool Current(const Token&){return true;}
}
'''
production += "\n" + block(main, "static bool PresentLivingMountAnim(")
production += "\n" + block(main, "static bool PlayVehicleAnim(")
tests = r'''
int main(){
 using namespace LivingMount;
 AnimData data;BaseProcess process;Actor horse{&base,&data,&process};
 BSAnimGroupSequence old,foreign;
 data.animSequence[4]=&foreign;foreign.frequency=0.7f;
 for(unsigned target:{kJumpStartGroup,kJumpLoopGroup,kJumpLandGroup}){
  for(unsigned easing:{NiControllerSequence::kState_EaseIn,NiControllerSequence::kState_TransDest}){
   old={};old.state=easing;old.lastScaledTime=0.9f;old.frequency=0.05f;
   data.animSequence[1]=&old;data.animGroupIDs[1]=target==kJumpStartGroup ? kFastForwardGroup:kJumpStartGroup;
   clips[target]={};clips[target].cycleType=target==kJumpLoopGroup ? NiControllerSequence::kCycle_Loop:NiControllerSequence::kCycle_Clamp;
   s_livingMountCarryPending=true;unsigned before=requests;
   assert(PresentLivingMountAnim(&horse,target));
   assert(requests==before+1 && data.animSequence[1]==&clips[target]);
   assert(clips[target].lastScaledTime==0 && clips[target].offset==-12 && !s_livingMountCarryPending);
   assert(old.frequency==1 && data.animSequence[4]==&foreign && foreign.frequency==0.7f);
  }
 }
 assert(refusals==0);
 //ordinary gait turns retain their native refusal and retry behaviour.
 old={};old.state=NiControllerSequence::kState_EaseIn;
 data.animSequence[1]=&old;data.animGroupIDs[1]=kForwardGroup;
 unsigned blends=data.blends;
 assert(!PresentLivingMountAnim(&horse,kRightGroup) && data.blends==blends && refusals==1);
 //looping ground movement still carries stride phase using the pre-call span.
 old={};old.state=NiControllerSequence::kState_Animating;old.lastScaledTime=0.6f;
 data.animSequence[1]=&old;data.animGroupIDs[1]=kForwardGroup;
 clips[kFastForwardGroup]={};clips[kFastForwardGroup].endKeyTime=0.8f;
 assert(PlayVehicleAnim(&horse,kFastForwardGroup));
 assert(clips[kFastForwardGroup].lastScaledTime==0 && s_livingMountCarryPending);
 assert(std::fabs(s_livingMountCarryPhase-0.48f)<0.001f);
 //native playback can restart the same trot sequence during the canter handoff
 auto& trot=clips[kFastForwardGroup];
 for(bool enabled : {false,true}) for(bool active : {false,true}){
  profile.mountRiderPhaseCarry=enabled;
  trot.state=active?NiControllerSequence::kState_Animating:NiControllerSequence::kState_Inactive;
  trot.lastScaledTime=.627f;
  data.animSequence[1]=&trot;data.animGroupIDs[1]=kFastForwardGroup;
  assert(PlayVehicleAnim(&horse,kFastForwardGroup));
  assert(s_livingMountCarryPending==(active&&enabled));
  if(s_livingMountCarryPending)assert(std::fabs(s_livingMountCarryPhase-.627f)<.0001f);
 }
 //the fall loop cannot lend its phase to the next gait, despite both being loops.
 old={};old.state=NiControllerSequence::kState_Animating;old.lastScaledTime=0.9f;
 data.animSequence[1]=&old;data.animGroupIDs[1]=kJumpLoopGroup;
 assert(PlayVehicleAnim(&horse,kFastForwardGroup));
 assert(clips[kFastForwardGroup].lastScaledTime==0 && !s_livingMountCarryPending);
 old={};old.state=NiControllerSequence::kState_Animating;old.lastScaledTime=0.9f;old.cycleType=NiControllerSequence::kCycle_Clamp;
 data.animSequence[1]=&old;data.animGroupIDs[1]=kForwardGroup;
 assert(PlayVehicleAnim(&horse,kFastForwardGroup));assert(!s_livingMountCarryPending);
 //missing destinations fail cleanly; no synthetic sequence or frame timer is installed.
 missing=true;old={};old.state=NiControllerSequence::kState_EaseIn;
 data.animSequence[1]=&old;data.animGroupIDs[1]=kForwardGroup;
 assert(!PresentLivingMountAnim(&horse,kJumpLandGroup) && !s_livingMountCarryPending);
 missing=false;assert(PresentLivingMountAnim(&horse,kJumpLandGroup));
 assert(!PresentLivingMountAnim(nullptr,kJumpLoopGroup));
 std::puts("horse air animations: native easing release, first-frame playback, gait phase, foreign slots and missing assets passed");
}
'''
with TemporaryDirectory() as folder:
    cpp = Path(folder) / "horse-air-animation.cpp"
    exe = Path(folder) / "horse-air-animation"
    cpp.write_text(fixture + production + tests)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-Wall", "-Wextra",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                    "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
