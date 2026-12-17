"""check the mounted picker against ActorMover's split intent/published contract."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/RiderAnim.cpp").read_text()
main = (root / "drivables/MountAnimation.cpp").read_text()


def block(text, name):
    start = text.index(name)
    brace = text.index("{", start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


enums = block((root / "nvse/GameObjects.h").read_text(), "enum MovementFlags")
fixture = r'''
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include "drivables/LivingMount.h"
#define __fastcall
using UInt32=unsigned;using LONG=int;
constexpr unsigned kMaxAiSessions=8;
volatile LONG s_livingMountRootMotionRefIDs[1+kMaxAiSessions]={};
LONG InterlockedCompareExchange(volatile LONG* p,LONG value,LONG expected){auto old=*p;if(old==expected)*p=value;return old;}
struct ActorMover {
 ENUMS;
 bool forcedMoveMode=false;
 unsigned forcedMovementFlags=0,movementFlags2=0,requests=0;
 //the engine primitive writes only intent; the worker publishes later.
 void ForceMoveMode(unsigned flags){forcedMoveMode=true;forcedMovementFlags=flags;++requests;}
};
struct Actor {unsigned refID=42;ActorMover* actorMover=nullptr;};
namespace HorseLead { unsigned led=0; bool OwnsMovement(unsigned id){return led && id==led;} }
namespace CowboyLasso { bool OwnsHorseMovement(unsigned){return false;} }
unsigned calls=0;
unsigned Original(Actor* actor){++calls;return actor&&actor->actorMover?actor->actorMover->movementFlags2:0;}
auto s_original=Original;
'''.replace("ENUMS", enums)
production = "\n".join((
    block(source, "static bool IsActiveLivingMount("),
    block(source, "static UInt32 __fastcall PickMovementFlags("),
    block(main, "UInt32 LivingMountMoveMode("),
    block(main, "bool SetLivingMountMoveMode(")))
tests = r'''
int main(){
 ActorMover mover;Actor actor;actor.actorMover=&mover;
 constexpr unsigned walk=ActorMover::kMoveFlag_Forward|ActorMover::kMoveFlag_Walking;
 constexpr unsigned run=ActorMover::kMoveFlag_Forward|ActorMover::kMoveFlag_Running;
 constexpr unsigned physical=ActorMover::kMoveFlag_Fall|ActorMover::kMoveFlag_Swimming;
 mover.movementFlags2=walk|physical;
 assert(SetLivingMountMoveMode(&actor,LivingMount::kIdleGroup));
 assert(mover.requests==1&&mover.movementFlags2==(walk|physical));
 assert(PickMovementFlags(&actor,nullptr)==(walk|physical)); //foreign forced actor
 s_livingMountRootMotionRefIDs[0]=42;
 for(int i=0;i<120;++i){
  SetLivingMountMoveMode(&actor,LivingMount::kIdleGroup);
  assert(PickMovementFlags(&actor,nullptr)==physical);
 }
 assert(mover.requests==1&&mover.movementFlags2==(walk|physical));
 //a lost override or a replaced mover must be restored even at unchanged gait.
 mover.forcedMoveMode=false;SetLivingMountMoveMode(&actor,LivingMount::kIdleGroup);
 assert(mover.requests==2&&PickMovementFlags(&actor,nullptr)==physical);
 for(unsigned g:{LivingMount::kJumpLoopForwardGroup,LivingMount::kJumpLoopBackwardGroup,
   LivingMount::kDodgeBackGroup,LivingMount::kDodgeForwardGroup}){
  SetLivingMountMoveMode(&actor,g);assert(PickMovementFlags(&actor,nullptr)==(run|physical));
 }
 SetLivingMountMoveMode(&actor,LivingMount::kBackwardGroup);
 assert(PickMovementFlags(&actor,nullptr)==(ActorMover::kMoveFlag_Backward|ActorMover::kMoveFlag_Walking|physical));
 s_livingMountRootMotionRefIDs[0]=0;s_livingMountRootMotionRefIDs[8]=42;
 SetLivingMountMoveMode(&actor,LivingMount::kIdleGroup);assert(PickMovementFlags(&actor,nullptr)==physical);
 s_livingMountRootMotionRefIDs[8]=0;assert(PickMovementFlags(&actor,nullptr)==(walk|physical));
 HorseLead::led=42;assert(PickMovementFlags(&actor,nullptr)==physical);HorseLead::led=0;
 mover.forcedMoveMode=false;assert(PickMovementFlags(&actor,nullptr)==(walk|physical));
 actor.actorMover=nullptr;assert(!SetLivingMountMoveMode(&actor,0)&&PickMovementFlags(&actor,nullptr)==0);
 assert(PickMovementFlags(nullptr,nullptr)==0&&calls>120);
 puts("mounted movement: stale publish, idle, gaits, physical flags, ownership and teardown PASS");
}
'''
with TemporaryDirectory() as temp:
    path = Path(temp) / "movement.cpp"
    path.write_text(fixture + production + tests)
    exe = Path(temp) / "movement"
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-I", str(root), str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
