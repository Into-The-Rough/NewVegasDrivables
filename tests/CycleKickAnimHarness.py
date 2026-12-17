"""Check production sprint transitions, animation ownership and kick contact."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/CycleAnim.cpp").read_text()


def function(name, prefix, arguments=r"[^;{}]*"):
    match = re.search(prefix + r"\s+" + name + r"\(" + arguments + r"\)\s*\{", source)
    assert match, name
    start = match.start()
    brace = source.index("{", start)
    depth = 1
    for end in range(brace + 1, len(source)):
        depth += (source[end] == "{") - (source[end] == "}")
        if not depth:
            return source[start:end + 1]
    raise AssertionError(name)


fixture = r'''
#include "drivables/CycleAnim.h"
#include "src/BuildMode.h"
#include <chrono>
#include "tests/CycleClockFixture.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
using UInt32=unsigned;using UInt8=unsigned char;
struct TESIdleForm {unsigned refID=0;struct {struct {const char* m_data=nullptr;}nifPath;}anim;};
struct NiControllerSequence {enum {kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut,kState_TransSource,kState_TransDest};};
struct BSAnimGroupSequence:NiControllerSequence {const char* sequenceName=nullptr;unsigned state=NiControllerSequence::kState_Animating;float lastScaledTime=0,weight=1,lastTime=0,frequency=1;};
struct AnimIdle {TESIdleForm* idleForm=nullptr;BSAnimGroupSequence* agSequence=nullptr;unsigned unk08=0,unk10=0;};
struct AnimData {
 enum {kSequence_SpecialIdle=7};
 void* nSceneRoot=this;void* controllerMngr=this;AnimIdle* idleAnim=nullptr;AnimIdle* queuedIdleAnim=nullptr;
 BSAnimGroupSequence* animSequence[8]={};TESIdleForm* request=nullptr;unsigned plays=0,stops=0,blends=0;struct Actor* actor=nullptr;
 unsigned byte0CD=0;void* object12C=nullptr;void* object130=nullptr;unsigned cancels=0;
 void PlayIdle(TESIdleForm* form){request=form;++plays;}
 void BlendSequence(unsigned){++blends;}
 void StopIdle(){idleAnim=nullptr;queuedIdleAnim=nullptr;++stops;}
};
struct BaseProcess {AnimData* data=nullptr;AnimData* GetAnimData(){return data;}};
struct Actor {BaseProcess* baseProcess=nullptr;unsigned refID=1;bool registered=true;};
namespace Drivables::Dynamite {bool busy=false;bool Busy(unsigned){return busy;}}
struct PlayerCharacter:Actor {AnimData* animData1stPerson=nullptr;static PlayerCharacter* GetSingleton();};
PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
#include "drivables/RideContinuation.h"
namespace Drivables::RideContinuation {
Token Capture(Actor* actor,AnimData* data,bool firstPerson){Token t;t.actor=actor;t.process=actor?actor->baseProcess:nullptr;t.animation=data;t.firstPerson=firstPerson;return t;}
bool Current(const Token& t){return !t.actor||(t.actor->registered&&t.actor->baseProcess==t.process&&(!t.animation||(t.process&&t.actor->baseProcess->GetAnimData()==t.animation)));}
}
template<class R> R ThisCall(unsigned address,AnimData* data){
 assert(address==0x498F80 && !data->queuedIdleAnim && data->idleAnim && !data->idleAnim->agSequence);
 return data->idleAnim->unk08!=3;
}
template<class R> R ThisCall(unsigned address,AnimData* data,AnimIdle** slot){assert(address==0x498670 && slot==&data->queuedIdleAnim);*slot=nullptr;++data->cancels;return R();}
template<class R> R ThisCall(unsigned address,AnimData* data,bool clearQueue,bool force){assert(address==0x498910 && !clearQueue);data->idleAnim=data->queuedIdleAnim;data->queuedIdleAnim=nullptr;++data->stops;return R();}
IDLE_CLEANUP
template<class... A>void Log(const char*,A...){}
namespace CycleAnim {using namespace CyclePolicy;
'''

fixture = fixture.replace("IDLE_CLEANUP", "namespace IdleCleanup" + (root / "drivables/IdleCleanup.h").read_text().split("namespace IdleCleanup", 1)[1])
entries = source[source.index("\tstruct Entry"):source.index("\n\tstatic bool s_built")]
selection = source[source.index("\tstatic UInt32 GroupCount"):source.index("\n\tstatic void BuildForms")]
production = "\n".join((
    function("KickSide", "int"),
    selection,
    function("BodyAnimData", "static AnimData\\*"),
    source[source.index("static bool Pending("):source.index("static void Play(")],
    function("Play", "static void"),
    function("Release", "static void"),
    function("KickSequence", "static BSAnimGroupSequence\\*"),
    function("StartKick", "bool"),
    function("KickContact", "bool"),
    function("PaceDismount", "static void"),
    function("Update", "void", r"Rider&[^;{}]*"),
))

tests = r'''
}
int main(){
 using namespace CycleAnim;using namespace CyclePolicy;
 TESIdleForm forms[kEntryCount],foreign;
 for(unsigned i=0;i<kEntryCount;++i){s_forms[i]=&forms[i];forms[i].anim.nifPath.m_data=kEntries[i].path;}
 AnimData data;BaseProcess process;process.data=&data;Actor npc;npc.baseProcess=&process;data.actor=&npc;
 AnimIdle idle,queued;BSAnimGroupSequence sequence;
 data.idleAnim=&idle;data.animSequence[7]=&sequence;idle.agSequence=&sequence;
 for(int side:{-1,1})for(bool sprinting:{false,true}){
  Rider r;r.active=true;r.machine.state=sprinting?kSSprint:kSRide;r.machine.stateTime=8;r.seenActive=true;r.currentLoop=true;
  bool loop=true;r.current=PickForm(r,sprinting?kGSprint:kGRideMed,&loop);idle.idleForm=r.current;
  assert(StartKick(r,&npc,side) && !r.currentLoop && !r.seenActive && data.request==r.current);
  assert(!KickContact(r,&npc));idle.idleForm=r.current;r.seenActive=true;
  sequence.sequenceName=side<0?"Meshes\\characters\\_male\\idleanims\\drivables\\cyclist_pack\\SpecialIdle_DrvCycle_KickLeft.kf":"Meshes\\characters\\_male\\idleanims\\drivables\\cyclist_pack\\SpecialIdle_DrvCycle_KickRight.kf";
  sequence.state=NiControllerSequence::kState_Animating;
  sequence.lastScaledTime=.2f;assert(!KickContact(r,&npc));
  sequence.lastScaledTime=.499f;assert(!KickContact(r,&npc));
  sequence.lastScaledTime=.5f;assert(KickContact(r,&npc));
  sequence.lastScaledTime=.666667f;assert(KickContact(r,&npc));
  sequence.lastScaledTime=.667f;assert(!KickContact(r,&npc));
  r.machine.stateTime=1;sequence.lastScaledTime=.6f;assert(KickContact(r,&npc) && KickSide(r)==side);
  sequence.lastScaledTime=1.3f;assert(!KickContact(r,&npc));
  sequence.lastScaledTime=.6f;idle.agSequence=nullptr;assert(!KickContact(r,&npc));
  BSAnimGroupSequence foreignSequence=sequence;idle.agSequence=&foreignSequence;assert(!KickContact(r,&npc));
  idle.agSequence=&sequence;
  sequence.sequenceName=side<0?"Meshes\\characters\\_male\\idleanims\\drivables\\cyclist_pack\\SpecialIdle_DrvCycle_KickLeft.kf":"Meshes\\characters\\_male\\idleanims\\drivables\\cyclist_pack\\SpecialIdle_DrvCycle_KickRight.kf";
  sequence.state=NiControllerSequence::kState_Inactive;assert(!KickContact(r,&npc));
  sequence.state=NiControllerSequence::kState_Animating;idle.idleForm=&foreign;assert(!KickContact(r,&npc));
  assert(!StartKick(r,&npc,side));
 }
 for(unsigned mode=0;mode<8;++mode){
  Rider r;r.active=true;r.machine.state=kSRide;r.seenActive=true;r.currentLoop=true;
  bool loop=true;r.current=PickForm(r,kGRideMed,&loop);idle.idleForm=r.current;data.queuedIdleAnim=nullptr;data.nSceneRoot=&data;
  switch(mode){case 0:r.active=false;break;case 1:r.seenActive=false;break;case 2:r.currentLoop=false;break;
   case 3:r.machine.state=kSJump;break;case 4:idle.idleForm=&foreign;break;case 5:queued.idleForm=&foreign;data.queuedIdleAnim=&queued;break;case 6:data.nSceneRoot=nullptr;break;case 7:Drivables::Dynamite::busy=true;break;}
  unsigned before=data.plays;assert(!StartKick(r,&npc,1) && data.plays==before);
 }
 Drivables::Dynamite::busy=false;
 for(bool airborne:{false,true}){
  Rider r;r.active=true;r.machine.state=kSRide;r.machine.stateTime=8;r.seenActive=true;r.currentLoop=true;
  bool loop=true;r.current=PickForm(r,kGRideMed,&loop);idle.idleForm=r.current;data.idleAnim=&idle;data.queuedIdleAnim=nullptr;data.nSceneRoot=&data;
  assert(StartKick(r,&npc,-1));
  Signals sig;sig.speedMS=6;sig.topSpeedMS=8;
  sequence.sequenceName="SpecialIdle_DrvCy_RideLoop_Medium_01";sequence.lastScaledTime=.6f;
  Update(r,&npc,sig,.1f);assert(!r.seenActive && !KickContact(r,&npc));
  idle.idleForm=r.current;idle.agSequence=nullptr;
  Update(r,&npc,sig,.1f);assert(!r.seenActive && !KickContact(r,&npc));
  idle.agSequence=&sequence;sequence.sequenceName="Meshes\\characters\\_male\\idleanims\\drivables\\cyclist_pack\\SpecialIdle_DrvCycle_KickLeft.kf";sequence.state=NiControllerSequence::kState_Animating;
  Update(r,&npc,sig,.1f);assert(r.seenActive && r.machine.stateTime==.6f && KickContact(r,&npc));
  unsigned stops=data.stops;
  if(airborne)sig.airborne=true;else {queued.idleForm=&foreign;data.queuedIdleAnim=&queued;}
  Update(r,&npc,sig,.01f);assert(!KickSide(r) && !KickContact(r,&npc));
  if(airborne)assert(data.stops==stops+1);
  else {
   assert(data.stops==stops && data.queuedIdleAnim==&queued);
   unsigned before=data.plays;Update(r,&npc,sig,.1f);assert(data.plays==before && r.yieldIdle);
   idle.idleForm=&foreign;data.queuedIdleAnim=nullptr;Update(r,&npc,sig,.1f);assert(data.plays==before);
   data.idleAnim=nullptr;Update(r,&npc,sig,.1f);assert(data.plays==before+1 && !r.yieldIdle);
  }
 }
 for(bool seen:{false,true})for(float dt:{.02f,.1f}){
  Rider r;r.active=true;r.machine.state=kSSprint;r.machine.sprintHeld=1;r.seenActive=seen;r.currentLoop=true;
  bool loop=true;r.current=PickForm(r,kGSprint,&loop);TESIdleForm* sprint=r.current;
  idle.idleForm=seen?sprint:PickForm(r,kGRideMed,&loop);
  data.idleAnim=&idle;data.queuedIdleAnim=nullptr;data.nSceneRoot=&data;
  Signals sig;sig.speedMS=6;sig.topSpeedMS=8;sig.sprint=false;
  unsigned before=data.plays;
  Update(r,&npc,sig,dt);
  assert(r.machine.state==kSRide && r.machine.stateTime==0 && r.current!=sprint && r.currentLoop);
  if(seen)assert(data.plays==before+1 && data.request==r.current);
  else assert(data.plays==before && idle.idleForm==r.current && !r.requests);
  idle.idleForm=r.current;before=data.plays;
  for(unsigned i=0;i<100;++i)Update(r,&npc,sig,dt);
  assert(r.machine.state==kSRide && data.plays==before);
 }
 puts("PASS production kick animation ownership/contact and immediate sprint replacement through PlayIdle at 20/100 ms, including delayed clips and stable normal riding");
}
'''

with TemporaryDirectory(prefix="cycle-kick-anim-") as directory:
    cpp = Path(directory) / "test.cpp"
    exe = Path(directory) / "test"
    cpp.write_text(fixture + entries + "\nstatic TESIdleForm* s_forms[kEntryCount];\nstatic unsigned s_serial=0;\n" + production + tests.replace('kGRideMed', 'kGRideSlow'))
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
