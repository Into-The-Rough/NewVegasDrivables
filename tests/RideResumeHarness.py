"""Check restored seating and later exits using the production horse/car startup."""
from pathlib import Path
from TransitionFixtureSchema import legacy_transition_schema
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
horse = (root / "drivables/HorseMount.cpp").read_text()
car = (root / "drivables/CarAnim.cpp").read_text()
driver = legacy_transition_schema((root / "drivables/RiderAnim.cpp").read_text())
core = (root / "Drivables.cpp").read_text()


def block(source, signature):
    start = source.index(signature)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


postload = block(core, "void OnPostLoad(")
assert "StartDriving((TESObjectREFR*)form, true);" in postload
start = block(core, "static void StartDriving(TESObjectREFR* veh, bool resume)\n")
assert "StartLivingMount(actor, resume);" in start
assert "StartSeatedRider(pc, veh, !resume);" in start
living_start = block(core, "static void StartLivingMount(")
assert "HorseMount::Begin(pc, mount, !resume);" in living_start
startup_hide = re.search(r"SetPlayerCulled\(pc, ([^;]+)\);", living_start).group(1)
assert "animateMount && s_cur->mountCarAnimated" in block(driver, "void StartSeatedRider(")
assert "StartDriving(TESObjectREFR* veh, bool resume = false);" in core
if 'namespace RideTransitionAccess' in core:
    assert "StartDriving(veh);" in block(core, "void CommitEntry(")
    assert "Access::CommitEntry(veh, dt);" in block((root / 'drivables/RideTransition.cpp').read_text(), 'void Update(State& state, float dt)')
else:
    assert "StartDriving(veh);" in block(core, "static void UpdateMountTransition(")
assert "BeginRider(*r, rider, horse, true)" in block(horse, "bool AiBegin(")

fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <initializer_list>
#include "drivables/HorseAction.h"
#include "drivables/HorseBoarding.h"
#include "drivables/HorseSlope.h"
#include "drivables/CarAnim.h"
#include "drivables/HorsePivotTrace.h"
#include "drivables/HorseRearJump.h"
#include "drivables/HorseAffinity.h"
#include "drivables/HorseStandingGround.h"
using UInt8=unsigned char; using UInt32=unsigned; using SInt32=int; using LONG=int;
struct TESIdleForm {} idle;
struct TESObjectCELL {unsigned refID=0;};
struct TESObjectREFR {unsigned refID=0;TESObjectCELL* parentCell=nullptr;};
struct Actor:TESObjectREFR {};
struct PlayerCharacter:Actor {
 bool thirdPerson=true; bool IsThirdPerson(){return thirdPerson;} void* GetRefNiNode(){return this;}
 static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;}
};
struct NiNode {};struct NiAVObject {};struct NiVector3 {};struct NiMatrix33 {};
struct NiControllerSequence {int m_uiRefCount=0;};
struct BSAnimGroupSequence:NiControllerSequence {};
void NiReleaseObject(NiControllerSequence* s){assert(s->m_uiRefCount>0);--s->m_uiRefCount;}
void Log(const char*,...){}
void InterlockedExchange(volatile LONG* slot,LONG value){*slot=value;}
namespace Drivables {
 struct MountEntryAnchor {void* scene=nullptr;void Capture(void* root){scene=root;}};
 struct {struct {bool mountRiderAnim=true;} cfg;} bank;
 auto s_cur=&bank;
 unsigned rootMotionID=0,released=0;
 TESObjectREFR* forms[2]={};
 TESObjectREFR* LookupForm(unsigned id){for(auto form:forms)if(form&&form->refID==id)return form;return nullptr;}
 namespace HorseBoarding { Move mode = Move::Ordinary; Move Current(unsigned){return mode;} }
 namespace HorseStandingGround {void Release(unsigned){++released;}bool Take(unsigned,Pose&){return false;}}
 void SetLivingMountRootMotionRef(unsigned slot,unsigned id){assert(slot==0);rootMotionID=id;}
}
namespace HorseMount {
using Drivables::HorseBoarding::Move;
'''
for signature in ("enum Clip :", "enum Action :", "enum DeathClip :", "enum HitClip :",
                  "struct MountedPat\n", "struct Rider\n"):
    fixture += block(horse, signature) + ";\n"
for name in ("kMountSeconds", "kMountHandover", "kDismountSeconds"):
    fixture += re.search(r"constexpr float " + name + r" = [^;]+;", horse)[0] + "\n"
fixture += r'''
TESIdleForm* s_forms[kClipCount]={};
struct {const char* name="clip";} kEntries[kClipCount];
bool s_buildAttempted=true,s_buildOk=true,s_mountFromRight=false;
volatile LONG s_activeSnapshot=0;
Rider s_player; Drivables::MountEntryAnchor s_entryAnchor;
bool BuildForms(){return s_buildOk;}
bool EndRider(Rider& r,Actor*){r.active=false;r.horseRefID=0;return true;}
void ClearHitState(Rider& r){r.hitActive=false;}
void ResetActionState(Rider& r){r.action=HorseAction::State();}
void ResetVisual(Rider&,Actor*){}
'''
for signature in ("static Clip BoardingClip(", "float MountClipSeconds(", "static void EndReloadHold(", "static bool BeginRider(", "bool Begin(PlayerCharacter* pc,",
                  "void PlayerRevealed()", "static float BeginDismountClipFor("):
    fixture += block(horse, signature) + "\n"
fixture += "bool StartupHide(PlayerCharacter* pc, bool resume) { auto& s_cfg=Drivables::bank.cfg; return " + startup_hide + "; }\n"
fixture += r'''
void Check(){
 auto pc=PlayerCharacter::GetSingleton();pc->refID=20;
 for(bool third:{false,true})for(bool animate:{false,true})for(bool resume:{false,true}){
  pc->thirdPerson=third;Drivables::bank.cfg.mountRiderAnim=animate;
  assert(StartupHide(pc,resume)==!(third && animate && !resume));
 }
 pc->thirdPerson=true;Drivables::bank.cfg.mountRiderAnim=1;
 TESObjectREFR mount;mount.refID=70;
 Drivables::forms[0]=pc;Drivables::forms[1]=&mount;
 for(auto& form:s_forms)form=&idle;
 for(bool side:{false,true})for(bool animate:{false,true}){
  s_player=Rider();s_player.player=true;s_mountFromRight=side;
  //a load must also discard a previous entry interrupted before its reveal.
  s_player.mountArmed=true;s_player.mountHold=0.7f;s_player.currentClip=kMountLeft;
  BSAnimGroupSequence seat;seat.m_uiRefCount=2;s_player.reloadSeat=&seat;s_player.reloadHold=true;
  assert(Begin(pc,&mount,animate));assert(bool(s_entryAnchor.scene)==animate);
  assert(!s_player.reloadSeat&&!s_player.reloadHold&&seat.m_uiRefCount==1);
  assert(s_player.active&&s_activeSnapshot&&Drivables::rootMotionID==mount.refID);
  assert(s_player.riderRefID==pc->refID&&s_player.horseRefID==mount.refID);
  assert(!s_player.mountArmed&&!s_player.mountClipRunning);
  assert(s_player.desiredClip==(animate?(side?kMountRight:kMountLeft):kIdle));
  assert((s_player.mountHold>0)==animate);
  for(int frame=0;frame<600;++frame)PlayerRevealed();
  assert((s_player.mountHold>0)==animate);
  assert(BeginDismountClipFor(s_player)>0);
  assert(s_player.dismountClip==(side?kDismountRight:kDismountLeft));
  assert(s_player.mountHold==0&&!s_player.mountArmed);
 }
 for(auto move:{Move::Shoulder,Move::Alongside,Move::Walk,Move::Hop})for(bool side:{false,true}){
  Drivables::HorseBoarding::mode=move;
  s_player=Rider();s_player.player=true;s_mountFromRight=side;
  assert(Begin(pc,&mount,true));
  auto clip=move==Move::Shoulder?(side?kShoulderRight:kShoulderLeft):
    move==Move::Alongside?(side?kRunningRight:kRunningLeft):
    move==Move::Walk?(side?kWalkMountRight:kWalkMountLeft):(side?kHopMountRight:kHopMountLeft);
  assert(s_player.desiredClip==clip);
  assert(s_player.mountHold==MountClipSeconds(mount.refID)-kMountHandover);
  assert(s_player.mountHold==Drivables::HorseBoarding::Seconds(move)-kMountHandover);
  assert(Begin(pc,&mount,false)&&s_player.desiredClip==kIdle);
  s_forms[clip]=nullptr;
  assert(Begin(pc,&mount,true)&&s_player.desiredClip==(side?kMountRight:kMountLeft));
  s_forms[clip]=&idle;
 }
 Drivables::HorseBoarding::mode = Drivables::HorseBoarding::Move::Ordinary;
 s_player=Rider();s_player.player=true;
 s_forms[kMountLeft]=s_forms[kMountRight]=nullptr;
 assert(Begin(pc,&mount,false)&&s_player.desiredClip==kIdle&&s_player.mountHold==0);
 assert(BeginDismountClipFor(s_player)>0);
 assert(!Begin(nullptr,&mount,false));
 assert(!Begin(pc,nullptr,false));
 s_buildOk=false;assert(!Begin(pc,&mount,false));s_buildOk=true;
 Drivables::bank.cfg.mountRiderAnim=false;assert(!Begin(pc,&mount,false));
 puts("horse restore: seated start, delayed reveal, ordinary entry and later exit PASS");
}
}
namespace CarAnim {
'''
fixture += block(car, "enum Transition :") + ";\n"
fixture += r'''
constexpr unsigned kPackCount=1;
struct Pack {bool built=false,buildOk=false;} s_packs[kPackCount];
TESIdleForm* s_transitionForms[CarTransitionProfile::kCount][kTransitionCount]={};
bool s_transitionBuilt[CarTransitionProfile::kCount]={};
namespace CarAnimAssets {
 struct Transition {TESIdleForm* forms[kTransitionCount];};
 struct Definition {struct {float seconds;} mount,dismount;};
 const Transition* GetTransition(unsigned short){return nullptr;}
 const Definition* TransitionDefinition(unsigned short){return nullptr;}
}
unsigned arms=0;
UInt8 ResolvePack(unsigned base){return CarTransitionProfile::Supported(base)?0:kPackCount;}
void BuildForms(Pack& pack,TESIdleForm*){pack.built=pack.buildOk=true;}
void BuildTransitions(unsigned profile,TESIdleForm*){
 s_transitionBuilt[profile]=true;
 for(auto& form:s_transitionForms[profile])form=&idle;
}
namespace HandoffTrace {void Reset(Actor*,bool){}}
void ArmTransition(Rider& r,Actor*,UInt8 transition){r.transition=transition;++arms;}
'''
fixture += block(car, "struct TransitionEntry\n") + ";\n"
fixture += block(car, "static const TransitionEntry kTransitions[") + ";\n"
for signature in ("bool TransitionAvailable(const Rider& r)\n", "static TESIdleForm* TransitionForm(",
                  "static float TransitionLength(", "bool Begin(Rider&", "float BeginDismount(Rider&"):
    fixture += block(car, signature) + "\n"
fixture += r'''
void Check(){
 auto pc=PlayerCharacter::GetSingleton();
 for(auto profile:CarTransitionProfile::kProfiles)for(bool animate:{false,true}){
  Rider r;r.transition=kTransitionMount;r.transitionTime=1;
  arms=0;assert(Begin(r,pc,&idle,profile.baseLow,animate));
  assert(r.active&&r.transition==(animate?kTransitionMount:kTransitionNone));
  assert(arms==unsigned(animate));
  if(!animate){
   CarAnimPolicy::Available available;
   available.group[CarAnimPolicy::kGIdle]=true;
   auto decision=CarAnimPolicy::Step(r.machine,Signals(),1.0f/60,available);
   assert(decision.request&&decision.state==CarAnimPolicy::kSIdle);
  }
  assert(BeginDismount(r,pc)>0&&r.transition==kTransitionDismount);
  assert(arms==unsigned(animate)+1);
 }
 Rider r;Actor npc;
 assert(Begin(r,&npc,&idle,CarTransitionProfile::kProfiles[0].baseLow,true));
 assert(!r.transition&&BeginDismount(r,&npc)==0);
 assert(!Begin(r,pc,nullptr,CarTransitionProfile::kProfiles[0].baseLow,false));
 assert(!Begin(r,pc,&idle,0,false));
 puts("car restore: all seven profiles skip get-in, retain idle/get-out and normal entry PASS");
}
}
'''
#exercise the actual entry-sound and ignition gates, with audio calls counted.
sound = block(start, "if (!resume && " + ("RideTransition::DoorSoundAllowed(" if 'namespace RideTransitionAccess' in core else "DoorTransitionSoundAllowed("))
sound = sound.replace('RideTransition::DoorSoundAllowed(', 'DoorTransitionSoundAllowed(')
ignition = start[start.index("else if (s_aiDriving) StartVehicleLoops();"):]
ignition = ignition[:ignition.index("\n\t\t}")]
fixture += r'''
namespace EntryAudio {
struct {int sndDoorEnter=1,sndDoorLayer=2;float sndDoorEnterGain=1;bool vtol=false,kick=false;} s_cfg;
bool s_aiDriving=false;unsigned s_mountDoorMask=1,s_vehRefID=0,sounds=0,ignitions=0,loops=0;
bool DoorTransitionSoundAllowed(TESObjectREFR*,unsigned){return true;}
void PlayAttachedVehicleSound(int,float){++sounds;}
void TryIgnite(){++ignitions;}
void StartVehicleLoops(){++loops;}
bool IsVtolAircraft(decltype(s_cfg)& cfg){return cfg.vtol;}
namespace Kickstart {bool Due(decltype(s_cfg)& cfg,bool,unsigned){return cfg.kick;}}
void Start(bool resume){
 TESObjectREFR* veh=nullptr;
''' + sound + "\n if(false){} " + ignition + r'''
}
void Check(){
 Start(true);assert(!sounds&&!ignitions&&!loops);
 Start(false);assert(sounds==2&&ignitions==1);
 s_cfg.vtol=true;Start(true);assert(ignitions==2);
 s_cfg.kick=true;Start(false);assert(ignitions==2);s_cfg.kick=false;
 s_aiDriving=true;Start(false);assert(loops==1);
 puts("restored cars: no entry sounds/ignition; ordinary entry, vtol startup and kickstart deferral retained PASS");
}
}
int main(){HorseMount::Check();CarAnim::Check();EntryAudio::Check();}
'''

with TemporaryDirectory(prefix="drv-ride-resume-") as tmp:
    path = Path(tmp) / "resume.cpp"
    path.write_text(fixture)
    for sanitize in (False, True):
        binary = Path(tmp) / ("resume-sanitized" if sanitize else "resume")
        flags = (["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
                 if sanitize else ["-O2"])
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                        *flags, "-I", str(root), str(path), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
