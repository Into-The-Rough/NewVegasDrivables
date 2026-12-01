"""Exercise the greeting adapter against the action gate verified at 0x8DA420."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
horse = (root / 'drivables/HorseMount.cpp').read_text()
dialogue = (root / 'drivables/MountDialogue.cpp').read_text()
process = (root / 'nvse/GameProcess.h').read_text()


def function(text, signature):
    start = text.index(signature)
    end = text.index('\n\t}', start) + len('\n\t}')
    return text[start:end]


clips = horse[horse.index('\tenum Clip :'):horse.index('\tenum Action :')]
entries = horse[horse.index('\tstatic const Entry kEntries['):]
entries = entries[:entries.index('\n\t};') + len('\n\t};')]
actions = process[process.index('enum AnimAction'):process.index('\nstruct KFModel;')]
source = dialogue[dialogue.index('namespace Drivables::MountDialogue'):]
source = source[:source.index('\n\t//0x8da56c')] + '\n}\n'

fixture = r'''
#include "drivables/MountPairRegistry.h"
#include "drivables/HorseRearJumpAssets.h"
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#define __thiscall
#define __fastcall
#define __stdcall
using UInt8=std::uint8_t;using UInt16=std::uint16_t;using UInt64=std::uint64_t;
using SInt16=std::int16_t;
struct TESIdleForm{unsigned refID=0;};
struct BSAnimGroupSequence{};
struct AnimIdle {BSAnimGroupSequence* agSequence;TESIdleForm* idleForm;};
struct AnimData {AnimIdle* idleAnim;AnimIdle* queuedIdleAnim=nullptr;};
struct HighProcess {
 unsigned processLevel=0;
 SInt16 currentAction=-1;
 BSAnimGroupSequence* currentSequence=nullptr;
 AnimData* animData=nullptr;
};
struct Actor {unsigned refID;HighProcess* baseProcess;};
struct PlayerCharacter:Actor {static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
struct CallDetour {
 std::uintptr_t original;
 std::uintptr_t GetOverwrittenAddr() const {return original;}
};
namespace Drivables::MountProxyPair {
 Registry pairs, vehicles;
 unsigned VehicleForRider(unsigned id){unsigned horse=pairs.HorseForRider(id);return horse?horse:vehicles.HorseForRider(id);}
 unsigned HorseForRider(unsigned id){return pairs.HorseForRider(id);}
}
std::function<void()> onSight;
bool cachedSight=true;
bool NativeSight(Actor*,Actor*) {if(onSight)onSight();return cachedSight;}
'''
seat = '\nnamespace HorseMount {\n' + clips + entries + r'''
static TESIdleForm* s_forms[kClipCount]{};
static std::atomic<bool> s_seatLoopsReady{false};
''' + function(horse, '\tbool IsSeatLoop(') + '\n}\n'

tests = r'''
//0x8da420 accepts only none/block, then sit states 0/4/9. earlier failures return first.
bool NativeGate(HighProcess* p,bool visible=true,bool vats=false,bool dialogue=false,
                bool swimming=false,unsigned sit=0) {
 if(!visible || vats || dialogue || swimming)return false;
 int action=Drivables::MountDialogue::GreetingAction(p);
 return (action==kAnimAction_None || action==kAnimAction_Block) && (sit==0 || sit==4 || sit==9);
}
int main(){
 using namespace Drivables::MountDialogue;
 namespace P=Drivables::MountProxyPair;
 HighProcess process;
 player.refID=0x14;player.baseProcess=&process;
 TESIdleForm forms[HorseMount::kClipCount],foreign;
 BSAnimGroupSequence sequence,otherSequence;
 AnimIdle idle{&sequence,&forms[HorseMount::kIdle]};
 AnimData data{&idle};process.animData=&data;process.currentSequence=&sequence;
 process.currentAction=kAnimAction_Wait_For_Special_Idle;
 P::pairs.Bind(player.refID,0xff000800);
 for(unsigned i=0;i<HorseMount::kClipCount;++i)HorseMount::s_forms[i]=&forms[i];
 assert(!NativeGate(&process)); //form table has not been published
 HorseMount::s_seatLoopsReady.store(true,std::memory_order_release);
 assert(NativeGate(&process));
 assert(process.currentAction==kAnimAction_Wait_For_Special_Idle && process.currentSequence==&sequence);
 //every gait loop may greet; mounts, dismounts, jumps, sword swings and pats remain busy.
 for(unsigned i=0;i<HorseMount::kClipCount;++i){
  idle.idleForm=&forms[i];
  assert(NativeGate(&process)==HorseMount::kEntries[i].loop);
 }
 idle.idleForm=&foreign;assert(!NativeGate(&process));
 idle.idleForm=&forms[HorseMount::kIdle];
 for(int action=kAnimAction_None;action<=kAnimAction_ReloadLoop;++action){
  process.currentAction=action;
  assert(NativeGate(&process)==(action==kAnimAction_None || action==kAnimAction_Block
                             || action==kAnimAction_Wait_For_Special_Idle));
  assert(process.currentAction==action);
 }
 process.currentAction=kAnimAction_Wait_For_Special_Idle;
 assert(!NativeGate(&process,false) && !NativeGate(&process,true,true));
 assert(!NativeGate(&process,true,false,true) && !NativeGate(&process,true,false,false,true));
 assert(!NativeGate(&process,true,false,false,false,3));
 AnimIdle queued{&otherSequence,&forms[HorseMount::kDismountLeft]};
 data.queuedIdleAnim=&queued;assert(!NativeGate(&process));
 queued.idleForm=&forms[HorseMount::kWalk];assert(NativeGate(&process));
 data.queuedIdleAnim=nullptr;
 process.currentSequence=&otherSequence;assert(!NativeGate(&process));process.currentSequence=&sequence;
 idle.agSequence=nullptr;assert(!NativeGate(&process));idle.agSequence=&sequence;
 data.idleAnim=nullptr;assert(!NativeGate(&process));data.idleAnim=&idle;
 process.animData=nullptr;assert(!NativeGate(&process));process.animData=&data;
 HighProcess otherProcess=process;assert(!NativeGate(&otherProcess));
 P::pairs.Reset();assert(!NativeGate(&process)); //dismount, cars, world reset
 P::vehicles.Bind(player.refID,0xff000900);
 TESIdleForm cycleLoop{123},trick{124};idle.idleForm=&cycleLoop;
 SetRideLoop(123);assert(NativeGate(&process));
 idle.idleForm=&trick;assert(!NativeGate(&process));
 idle.idleForm=&cycleLoop;queued.idleForm=&trick;data.queuedIdleAnim=&queued;
 assert(!NativeGate(&process));data.queuedIdleAnim=nullptr;
 SetRideLoop(0);assert(!NativeGate(&process));
 P::vehicles.Reset();SetRideLoop(123);assert(!NativeGate(&process));
 SetRideLoop(0);idle.idleForm=&forms[HorseMount::kIdle];
 P::pairs.Bind(player.refID,0xff000801);assert(NativeGate(&process));
 //cached sight is observed, never forced true. captured values survive a chained callback.
 s_sight.original=(std::uintptr_t)NativeSight;
 Actor speaker{0xa23b7,nullptr};
 for(bool visible:{false,true}){
  cachedSight=visible;
  assert(Seen(&speaker,nullptr,&player)==visible);
 }
 onSight=[&]{P::pairs.Reset();player.baseProcess=nullptr;speaker.refID=0;};
 assert(Seen(&speaker,nullptr,&player));
 assert((unsigned)(s_last.load()>>32)==0xa23b7);
 assert(s_unseen.load()==1);
 std::puts("mount dialogue: native action gate, riding loops, busy states, unchanged sight, reset and callback lifetime passed");
}
'''
with TemporaryDirectory(prefix='mount-dialogue-') as directory:
    path = Path(directory)
    (path / 'harness.cpp').write_text(fixture + actions + seat + source + tests)
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(root),
                    str(path / 'harness.cpp'), '-o', str(path / 'harness')], check=True)
    subprocess.run([str(path / 'harness')], check=True)
