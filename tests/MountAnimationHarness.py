"""Replay player/AI publication against the pre-extraction implementation."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
old = subprocess.check_output(["git", "show", "e18fe74c:Drivables.cpp"], cwd=root, text=True)
module = (root / "drivables/MountAnimation.cpp").read_text()

def block(text, marker):
    a = text.index(marker)
    b = text.index("{", a) + 1
    depth = 1
    while depth:
        depth += (text[b] == "{") - (text[b] == "}")
        b += 1
    return text[a:b]

player = old[old.index("\t\tfloat presentedFrequency =", old.index("static void UpdateLivingMount(")):]
player = player[:player.index("\t\t//the rider follows the gait")]
ai = old[old.index("\t\tUInt32 presentedGroup = motion.animationGroup;", old.index("static void UpdateAiLivingMount(")):]
ai = ai[:ai.index("\t\t//the race planner works the jump key")]
replacements = {
    "s_curAnimGroup": "currentGroup", "s_cfg.animSpeedBase": "animationSpeed",
    "motion.animationFrequency": "desired.frequency", "motion.animationGroup": "desired.group",
    "s_livingMountLastOverlay": "input.lastOverlay", "s_livingMountSinceOverlay": "input.sinceOverlay",
    "s_livingMountSoloHold": "input.soloHold", "s_livingMountSolo": "input.solo",
    "s_livingMountSwimming": "input.swimming", "s_speed": "input.speed", "actionLocked": "input.actionLocked",
    "PresentLivingMountAnim(mount, presentedGroup)": "Present(state, mount, presentedGroup)",
}
for field in ["livingMountSlotEmptySeconds", "livingMountCarryPending", "livingMountCarryPhase", "livingMountCarryClock"]:
    replacements["s_" + field] = "state." + field
for field in ["livingMountDeferredGroup", "livingMountDeferredSeconds"]:
    replacements["s_cur->" + field] = "state." + field
for before, after in sorted(replacements.items(), key=lambda item: -len(item[0])):
    player = player.replace(before, after)
    ai = ai.replace(before, after)
legacy = "Frame Player(State& state, Actor* mount, UInt8& currentGroup, const Frame& desired, const Presentation& input, float animationSpeed, float dt) { UInt32 presentedGroup=desired.group;\n" + player + "return {presentedGroup,presentedFrequency};}\n"
legacy += "Frame Ai(State& state, Actor* mount, UInt8& currentGroup, const Frame& desired,float dt) {\n" + ai + "return {presentedGroup,presentedFrequency};}\n"
actual = block(module, "Frame Player(") + "\n" + block(module, "Frame Ai(")
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include "drivables/LivingMount.h"
using UInt8=unsigned char;using UInt32=unsigned;
struct NiControllerSequence { enum { kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut }; };
struct BSAnimGroupSequence:NiControllerSequence {
 unsigned state=kState_Animating;float beginKeyTime=0,endKeyTime=1,lastScaledTime=0,lastTime=0,frequency=1,offset=0;
 const char* sequenceName="test";
};
struct AnimData { enum {kSequence_Movement=1};BSAnimGroupSequence* animSequence[8]={};unsigned animGroupIDs[8]={}; };
struct Actor { AnimData data;BSAnimGroupSequence clip;bool present=true;bool accept=true;unsigned calls=0; };
#include "drivables/MountAnimation.h"
using namespace Drivables::MountAnimation;
void* GetVehicleAnimData(Actor* a){return a->present ? &a->data : nullptr;}
void SetSequenceFrequency(BSAnimGroupSequence* a,float f){if(a)a->frequency=f;}
namespace HorseAnimClock { void SeedPhase(BSAnimGroupSequence* s,float p,float c){s->lastScaledTime=p;s->offset=-c;} void DriveLoop(const BSAnimGroupSequence*){} }
void Log(const char*,...){}
//this equivalence replay covers the default, disabled motion-layer path
UInt32 PresentedGroup(Actor*,UInt32 group){return group;}
//clip identities come from the real header, without its engine type dependencies.
namespace HorseMount { enum { ENUMS }; }
bool IsMountWalkEndClip(UInt8 c){return c==HorseMount::kSoloWalkEndLeft||c==HorseMount::kSoloWalkEndRight;}
bool Drivables::MountAnimation::Present(State& s,Actor* a,unsigned group){
 ++a->calls;
 if(!a->accept)return false;
 a->data.animSequence[1]=group==LivingMount::kIdleGroup?nullptr:&a->clip;
 a->data.animGroupIDs[1]=group;
 s.livingMountCarryPending=group%2;
 s.livingMountCarryPhase=0.37f;s.livingMountCarryClock=3;
 return true;
}
'''
if 'RideContinuation::Capture' in actual:
    fixture += r'''
#include "drivables/RideContinuation.h"
namespace Drivables::RideContinuation {
Token Capture(Actor*,AnimData*,bool){return {};}
bool Current(const Token&){return true;}
}
namespace RideContinuation = Drivables::RideContinuation;
'''

#retain the production enum values (implicit enumerators included).
horse = (root / "drivables/HorseMount.h").read_text()
pos = horse.index("kSoloWalkStart")
a = horse.rfind("{", 0, pos)
b = horse.index("}", pos)
fixture = fixture.replace("ENUMS", horse[a+1:b])
test = r'''
int main(){
 State a[3],b[3];Actor x[3],y[3];UInt8 gx[3]={255,255,255},gy[3]={255,255,255};
 for(unsigned i=0;i<9000;++i){
  unsigned n=i%3;auto& l=x[n];auto& r=y[n];
  if(i%137==0){a[n]={};b[n]={};gx[n]=gy[n]=255;}
  if(i%71==0){a[n]=a[(n+1)%3];b[n]=b[(n+1)%3];}
  l.present=r.present=i%13!=0;l.accept=r.accept=i%7>2;
  l.data.animSequence[1]=i%5?&l.clip:nullptr;r.data.animSequence[1]=i%5?&r.clip:nullptr;
  l.clip.state=r.clip.state=i%4;l.clip.lastScaledTime=r.clip.lastScaledTime=(i%40)*0.02f;
  unsigned groups[]={LivingMount::kIdleGroup,LivingMount::kForwardGroup,LivingMount::kFastForwardGroup,LivingMount::kJumpStartGroup,LivingMount::kJumpLoopGroup,LivingMount::kJumpLandGroup};
  Frame desired{groups[(i/9)%6],(i%30)*0.1f};
  Presentation p{UInt8(i%11?255:HorseMount::kSoloWalkEndLeft),UInt8(groups[i%6]),i%17==0,i%19==0,float(i%500),"overlay",0.3f};
  Frame u=i%2?before::Player(a[n],&l,gx[n],desired,p,120,0.016f):before::Ai(a[n],&l,gx[n],desired,0.016f);
  Frame v=i%2?after::Player(b[n],&r,gy[n],desired,p,120,0.016f):after::Ai(b[n],&r,gy[n],desired,0.016f);
  assert(u.group==v.group&&u.frequency==v.frequency&&gx[n]==gy[n]&&l.calls==r.calls);
  assert(a[n].livingMountSlotEmptySeconds==b[n].livingMountSlotEmptySeconds);
  assert(a[n].livingMountDeferredGroup==b[n].livingMountDeferredGroup&&a[n].livingMountDeferredSeconds==b[n].livingMountDeferredSeconds);
  assert(a[n].livingMountCarryPending==b[n].livingMountCarryPending&&a[n].livingMountCarryPhase==b[n].livingMountCarryPhase&&a[n].livingMountCarryClock==b[n].livingMountCarryClock);
  assert(l.clip.frequency==r.clip.frequency&&l.clip.offset==r.clip.offset&&l.clip.lastScaledTime==r.clip.lastScaledTime);
 }
 puts("mount animation: 9000 frames, native refusal, empty slots, overlay holds, air groups, carry, bank copies/resets PASS");
}
'''
with TemporaryDirectory() as temp:
    path = Path(temp) / "animation.cpp"
    path.write_text(fixture + "namespace before {" + legacy + "}\nnamespace after {" + actual + "}\n" + test)
    for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
        exe = Path(temp) / "animation"
        subprocess.run(["g++", "-std=c++17", *flags, "-I", str(root), str(path), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
