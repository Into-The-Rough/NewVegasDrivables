"""exercise production mounted care against asynchronous native idle/holster contracts."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/HorseMount.cpp").read_text()


def block(text, name):
    start = text.index(name)
    brace = text.index("{", start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


state = '#include "drivables/HorseAffinity.h"\n#include "drivables/MountNoun.h"\n' + block(source, "struct MountedPat") + ";\n"
actions = block((root / "nvse/GameProcess.h").read_text(), "enum AnimAction") + ";\n"
signals = block((root / "drivables/HorseMount.h").read_text(), "struct Signals") + ";\n"
functions = "\n".join(block(source, n) for n in (
    "static void ReleasePatIdle(", "static void StopPat(", "bool PatActive()",
    "void CancelPat(", "bool RequestPat(", "static bool UpdatePat("))
idle_cleanup = block((root / "drivables/IdleCleanup.h").read_text(), "namespace IdleCleanup")
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include "drivables/HorseAffinity.h"
using UInt32=unsigned;
constexpr unsigned kPat=1,kNoClip=255;
constexpr float kPatSeconds=3;
unsigned requests=0,holsters=0,sounds=0,rewards=0,gunResets=0;
struct TESIdleForm {unsigned refID=0;} forms[3];
TESIdleForm* s_forms[]={&forms[0],&forms[1]};
struct NiVector3 {float x=0,y=0,z=0;};
struct NiControllerSequence {};
struct BSAnimGroupSequence:NiControllerSequence {bool active=false;float lastScaledTime=0,beginKeyTime=0;};
struct AnimIdle {TESIdleForm* idleForm=nullptr;BSAnimGroupSequence* agSequence=nullptr;unsigned unk08=1,unk10=0;};
AnimIdle seat{&forms[0]},pat{&forms[1]},foreign{&forms[2]};
struct AnimData {
 void* controllerMngr=this;unsigned byte0CD=0;
 void* nSceneRoot=this;void* actor=this;AnimIdle *idleAnim=nullptr,*queuedIdleAnim=nullptr;
 NiControllerSequence* animSequence[8]={};
 void BlendSequence(unsigned){}
 void StopIdle(){idleAnim=nullptr;queuedIdleAnim=nullptr;}
} data;
//native current-only stop preserves/promotes a foreign queued idle; queued
//release clears just that NiPointer. requests do not instantly start a clip.
template<class T> T ThisCall(unsigned address,AnimData*,AnimIdle** slot){
 assert(address==0x498670);assert(*slot!=&foreign);*slot=nullptr;return T{};
}
template<class T> T ThisCall(unsigned address,AnimData* d,bool clear,bool immediate){
 assert(address==0x498910&&!clear&&!immediate);
 d->idleAnim=d->queuedIdleAnim;d->queuedIdleAnim=nullptr;
}
namespace Drivables {namespace RideContinuation {struct Token{};Token Capture(void*,AnimData*,bool=false){return {};}bool Current(const Token&){return true;}}}
IDLE_CLEANUP;
struct BaseProcess {
 bool drawn=false,wants=false;int action=kAnimAction_None;
 bool IsWeaponOut(){return drawn;} bool GetWantsWeaponOut(){return wants;}
 int GetCurrentAction(){return action;}
} process;
struct TESObjectREFR {NiVector3 position;};
struct Actor:TESObjectREFR {
 unsigned refID=20;BaseProcess* baseProcess=&process;
 void SetWantsWeaponOut(bool out){assert(!out);++holsters;process.wants=false;}
};
struct PlayerCharacter:Actor {

 AnimData* animData1stPerson=nullptr;
 bool third=true;
 bool IsThirdPerson(){return third;}
 void ToggleFirstPerson(bool first){assert(!first);third=true;}
 static PlayerCharacter* GetSingleton();
} player;
namespace IdleHandover { bool Busy(AnimData* data){return data&&(data->idleAnim||data->queuedIdleAnim);} }
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
void RequestThirdPerson(PlayerCharacter* pc){pc->ToggleFirstPerson(false);}
namespace Drivables {using ::RequestThirdPerson;}
struct Rider {
 MountedPat pat;bool active=true,mountArmed=false,deathActive=false,hitActive=false,seenActive=false;
 float mountHold=0,dismountHold=0,swingHold=0,retry=0;
 unsigned riderRefID=20,horseRefID=42,currentClip=kNoClip;TESIdleForm* current=nullptr;
 bool action=false;
} s_player;
namespace HorseAction {bool Active(bool action){return action;}}
struct ReactionRide {bool still=true;};
ReactionRide ReactionState(unsigned){return {};}
namespace Drivables {
 namespace HorseReactions { bool MovingPat(unsigned,unsigned){return false;} void Touch(unsigned){++sounds;} }
 void ResetDriveByFire(){++gunResets;}
 void CornerMessage(const char*){}
 struct Config{bool livingMount=true,horseAppearance=true;char mountNoun[24]="horse";};
 struct Session{Config cfg;} session,*s_cur=&session;
 namespace MountAbility{bool Care(const Config& c){return c.livingMount&&c.horseAppearance;}}
 void SetSequenceFrequency(BSAnimGroupSequence*,float f){assert(f==1);}
 void PlayOneShotVol(const char*,float,NiVector3*){++sounds;}
 namespace HorseAffinity {Token BeginCare(unsigned,Care){return 1;} bool CompleteCare(unsigned id,Token,bool complete,bool){assert(id==42);if(complete)++rewards;return complete;}}
}
void Log(const char*,...){}
AnimData* BodyAnimData(Rider&,Actor*){return &data;}
bool IsOurs(TESIdleForm* f){return f==s_forms[0]||f==s_forms[1];}
bool Request(Rider&,AnimData* d,unsigned clip){assert(clip==kPat);++requests;d->queuedIdleAnim=&pat;return true;}
BSAnimGroupSequence* FormSequence(AnimData* d,TESIdleForm* f){
 return d->idleAnim&&d->idleAnim->idleForm==f?d->idleAnim->agSequence:nullptr;
}
bool SequenceActive(BSAnimGroupSequence* seq){return seq&&seq->active;}
'''
tests = r'''
TESObjectREFR horse;
Signals signal;
BSAnimGroupSequence sequence;
void Reset(){
 s_player={};player={};process={};data={};sequence={};pat.agSequence=&sequence;
 requests=holsters=sounds=rewards=gunResets=0;
 signal={};signal.controllerValid=signal.grounded=signal.canRear=true;
 s_forms[1]=&forms[1];
}
bool Tick(float dt=.1f){return UpdatePat(s_player,&player,&horse,signal,dt);}
void Start(){assert(RequestPat(&player));Tick(.25f);assert(requests==1);}
void Activate(float time){data.idleAnim=&pat;data.queuedIdleAnim=nullptr;sequence.active=true;sequence.lastScaledTime=time;}
int main(){
 Reset();Drivables::session.cfg.horseAppearance=false;assert(!RequestPat(&player)&&!PatActive()&&!requests);Drivables::session.cfg.horseAppearance=true;
 Reset();player.third=false;player.animData1stPerson=&data;data.idleAnim=&foreign;
 assert(!RequestPat(&player)&&!player.third&&!gunResets&&!PatActive());
 Reset();player.third=false;player.animData1stPerson=&data;data.queuedIdleAnim=&foreign;
 assert(!RequestPat(&player)&&!player.third&&!gunResets&&!PatActive());
 Reset();player.third=false;process.drawn=process.wants=true;data.idleAnim=&seat;
 assert(RequestPat(&player)&&player.third&&gunResets==1);
 signal.canRear=false;Tick(.5f);assert(!holsters&&!requests);
 signal.canRear=true;Tick(.25f);assert(holsters==1&&!requests&&!data.idleAnim);
 Tick();assert(holsters==1&&!requests);
 process.drawn=false;process.action=kAnimAction_Unequip_Weapon;Tick();assert(!requests);
 process.action=kAnimAction_None;Tick();assert(requests==1&&data.queuedIdleAnim==&pat);
 Tick(1);assert(!sounds&&!rewards); //request time is not stroke time
 Activate(.7f);Tick();assert(!sounds);
 Activate(1.1f);Tick();Tick();assert(sounds==1&&!rewards);
 Activate(2.99f);assert(!Tick());assert(!PatActive()&&rewards==1&&sounds==1);
 Tick();assert(rewards==1);
 Reset();Start();Tick(1.6f);assert(!PatActive()&&!rewards&&!data.queuedIdleAnim);
 Reset();Start();Activate(.6f);Tick();sequence.active=false;Tick();assert(!PatActive()&&!rewards);
 Reset();Start();Activate(2.8f);Tick();sequence.active=false;Tick();assert(!PatActive()&&rewards==1);
 Reset();Start();Activate(.5f);Tick();data.queuedIdleAnim=&foreign;Tick();
 assert(!PatActive()&&!rewards&&data.idleAnim==&foreign);
 Reset();data.queuedIdleAnim=&foreign;assert(!RequestPat(&player));
 Reset();s_forms[1]=nullptr;assert(!RequestPat(&player));
 Reset();s_player.mountHold=1;assert(!RequestPat(&player));
 Reset();Start();process.drawn=true;Tick();assert(!PatActive()&&!rewards);
 Reset();Start();signal.airborne=true;Tick();assert(!PatActive()&&!rewards);
 Reset();Start();CancelPat("key");assert(!PatActive()&&!rewards&&!data.queuedIdleAnim);
 Reset();assert(RequestPat(&player));signal.canRear=false;
 for(int n=0;n<102;++n)Tick();
 assert(!PatActive()&&!requests&&!rewards);
 puts("mounted pat: native holster, asynchronous idle, contact, completion, interruption PASS");
}
'''
with TemporaryDirectory() as temp:
    path = Path(temp) / "pat.cpp"
    path.write_text(actions + state + signals + fixture.replace("IDLE_CLEANUP", idle_cleanup) + functions + tests)
    exe = Path(temp) / "pat"
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-I", str(root), str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
