"""Exercise native race bailout boundaries without starting Fallout New Vegas."""
from pathlib import Path
from TransitionFixtureSchema import legacy_transition_schema
from tempfile import TemporaryDirectory
import subprocess

root=Path(__file__).resolve().parents[1]
source=legacy_transition_schema((root/'Drivables.cpp').read_text())

def extract(signature):
    start=source.index(signature)
    brace=source.index('{',start)
    depth=1
    for end in range(brace+1,len(source)):
        depth+=(source[end]=='{')-(source[end]=='}')
        if not depth:return source[start:end+1]
    raise AssertionError(signature)

fixture=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <functional>
#include "drivables/VehicleBailout.h"
using UInt32=unsigned;
using UInt8=unsigned char;
template<size_t N,class...A>int sprintf_s(char(&buffer)[N],const char*format,A...a){return snprintf(buffer,N,format,a...);}
constexpr unsigned eCtrlID_Activate=5,kKeyState_Pressed=1;
struct OSInputGlobals{static OSInputGlobals*GetSingleton(){return nullptr;}bool GetControlState(unsigned,unsigned){return false;}};
struct GameTimeGlobals{struct Global{float data=0;}*hour=nullptr,*timeScale=nullptr;static GameTimeGlobals*Get(){return nullptr;}};
void ControlPushText(unsigned,char*){}void CornerMessage(const char*){}
struct NiVector3 {float x=0,y=0,z=0;};
struct NiNode {unsigned m_flags=0;};
struct Actor;
unsigned pushes=0,damageCalls=0,stops=0;
float damageTotal=0,lastForce=0;
NiVector3 lastOrigin;
std::function<void()> onStop,onPush,onDamage;
struct Process {
 int GetKnockedState(){return 0;}
 void PushActorAway(Actor*,float x,float y,float z,float force){++pushes;lastOrigin={x,y,z};lastForce=force;if(onPush)onPush();}
};
struct TESForm {unsigned refID=0,typeID=0;bool actor=false;bool IsActor(){return actor;}};
struct TESObjectREFR:TESForm {NiVector3 position;};
struct Actor:TESObjectREFR {
 bool dead=false,ghost=false,loaded=true,knocked=false;Process process;Process* baseProcess=&process;NiNode node;
 bool GetDead(){return dead;}bool GetIsGhost(){return ghost;}bool GetHasKnockedState(){return knocked;}
 unsigned GetSitSleepState(){return 0;}
 NiNode* GetRefNiNode(){return loaded?&node:nullptr;}
 float AdjustPushForce(float force){return force+1;}
 void DamageHealthAndFatigue(float damage,float fatigue,Actor* source){assert(!fatigue && !source);++damageCalls;damageTotal+=damage;if(onDamage)onDamage();}
};
struct PlayerCharacter:Actor {static PlayerCharacter* GetSingleton();};
PlayerCharacter pc;Actor npc;TESObjectREFR sourceVehicle;
bool playerAvailable=true,npcAvailable=true,sourceAvailable=true;
PlayerCharacter* PlayerCharacter::GetSingleton(){return playerAvailable?&pc:nullptr;}
TESForm* LookupForm(unsigned id){if(id==20)return PlayerCharacter::GetSingleton();if(id==201 && npcAvailable)return &npc;return nullptr;}
TESObjectREFR* ResolveDrivable(unsigned id){return id==101 && sourceAvailable?&sourceVehicle:nullptr;}
constexpr unsigned kFormType_TESObjectREFR=1;
template<class... A>void Log(const char*,A...){}
#define __thiscall
struct VehicleSessionState {
 bool driving=true,driveActive=true;unsigned mountPhase=0,uncullFrames=0;struct{float speed=420;}planarMotion;
 struct {bool bicycle=true,motorcycle=false,deckPropulsion=false;}cfg;
 struct {unsigned refID=201;unsigned RefID()const{return refID;}}aiNpc;
};
VehicleSessionState s_playerSession,aiSession;
auto&s_cfg=s_playerSession.cfg;
struct BailoutSnapshot{VehicleBailout::Outcome outcome;bool bicycleFall=false,retainVehicleMotion=false;};
unsigned nativeFalls=0,s_hkProxyID=0;BailoutSnapshot lastFall;
TESObjectREFR riddenVehicle;
TESObjectREFR*ResolveVehicleRef(){return &riddenVehicle;}
BailoutSnapshot CaptureBailout(TESObjectREFR*vehicle){assert(vehicle==&riddenVehicle);return {};}
bool HkActive(){return true;}
void ApplyMovingBailout(const BailoutSnapshot&fall){++nativeFalls;lastFall=fall;s_playerSession.driving=false;}
namespace CrashMarker{void Place(unsigned){}}
bool playerBank=false,recovering=true;
VehicleSessionState* SessionForVehicle(unsigned id){return id==100?(playerBank?&s_playerSession:&aiSession):nullptr;}
bool IsAiBank(VehicleSessionState* bank){return bank==&aiSession;}
bool StopRideByVehicle(unsigned id,bool retain){assert(id==100 && !retain);++stops;aiSession.driving=false;if(onStop)onStop();return true;}
void StopDriving(bool at,bool fade,bool defer,bool retain,void*){assert(at && !fade && !defer && !retain);++stops;s_playerSession.driving=false;if(onStop)onStop();}
void SetPlayerCulled(PlayerCharacter* player,bool hidden){assert(player==&pc && !hidden);pc.node.m_flags=0;}
namespace Racing {bool KnockRider(UInt32,UInt32,UInt32);bool RecoveringKick(UInt32 veh,UInt32 rider){return recovering && veh==100 && rider==201;}}
namespace RideContinuation {
struct Token {};
Token Capture(PlayerCharacter*){assert(false && "prompt boundary is outside this race fixture");return {};}
bool Current(Token){assert(false && "prompt boundary is outside this race fixture");return false;}
}
//the knockdown watch is outside this race fixture, a standing player never reaches it
namespace RiderKnockdown {
struct Watch {int state=0;};
int Observe(Watch& w,Actor* a,float){w.state=a&&a->baseProcess?a->baseProcess->GetKnockedState():-1;return w.state;}
bool EndStuckRagdoll(Watch&,Actor*,float){assert(false && "no stuck ragdoll in this race fixture");return false;}
}
//the get-up prompt reads activate through the ride control layer, stubbed onto the same fake engine control the baseline read
namespace RideControls {bool ControlState(unsigned c,unsigned state){auto input=OSInputGlobals::GetSingleton();return input&&input->GetControlState(c,state);}}
namespace ShoveOffBike {
constexpr float kDamage=8,kGetUpWatchSeconds=8;
unsigned s_vehRefID=100,s_thrownVehID=0,s_pushNpcID=0,s_pushGeneration=0,s_watchGeneration=0;
NiVector3 s_pushOrigin;
float s_pushForce=0,s_pushDamage=8,s_pushDelay=0,s_watch=0,s_watchNext=0;
bool s_pushArmed=false,s_watchKnocked=false,s_getUpPrompted=false;
RiderKnockdown::Watch s_knock;
'''
after=extract('static void AfterRide(')
assert after.count('RideControls::ControlState(eCtrlID_Activate, kKeyState_Pressed)')==1 and 'input->GetControlState(' not in after
fixture+=extract('static void ThrowFrom(')+after+'\n}\n'+extract('bool Racing::KnockRider(')
tests=r'''
void fresh(){
 pushes=damageCalls=stops=0;damageTotal=0;onStop={};onPush={};onDamage={};
 s_playerSession={};aiSession={};playerBank=false;recovering=true;sourceAvailable=npcAvailable=playerAvailable=true;
 //the preserved delayed-push cases exercise the legacy deck branch
 s_cfg.deckPropulsion=true;nativeFalls=0;s_hkProxyID=0;
 npc.dead=npc.ghost=npc.knocked=false;npc.loaded=true;npc.baseProcess=&npc.process;npc.actor=true;npc.refID=201;
 pc.dead=pc.ghost=pc.knocked=false;pc.loaded=true;pc.baseProcess=&pc.process;pc.actor=true;pc.refID=20;pc.node.m_flags=0;
 sourceVehicle.position={1,2,3};
 using namespace ShoveOffBike;s_pushArmed=false;s_watch=0;s_pushDamage=8;++s_pushGeneration;
}
int main(){
 fresh();assert(Racing::KnockRider(100,201,101));assert(stops==1 && pushes==1 && lastForce==7 && lastOrigin.z==3 && !damageCalls);
 for(unsigned mode=0;mode<10;++mode){fresh();
  if(mode==0)npc.dead=true;if(mode==1)npc.ghost=true;if(mode==2)npc.loaded=false;if(mode==3)npc.baseProcess=nullptr;
  if(mode==4)sourceAvailable=false;if(mode==5)aiSession.cfg.motorcycle=true;if(mode==6)aiSession.aiNpc.refID=999;if(mode==7)aiSession.driving=false;if(mode==8)aiSession.planarMotion.speed=NAN;if(mode==9)sourceVehicle.position.z=NAN;
  assert(!Racing::KnockRider(100,201,101) && !pushes && !stops);
 }
 fresh();onStop=[](){npcAvailable=false;};assert(Racing::KnockRider(100,201,101) && !pushes);
 fresh();onStop=[](){recovering=false;};assert(!Racing::KnockRider(100,201,101) && !pushes);
 fresh();playerBank=true;assert(Racing::KnockRider(100,20,101));
 using namespace ShoveOffBike;assert(s_pushArmed && !pushes && !damageCalls && s_pushDamage==0);
 s_playerSession.uncullFrames=1;AfterRide(.3f);assert(!pushes && s_pushArmed);
 s_playerSession.uncullFrames=0;pc.node.m_flags=1;AfterRide(.1f);assert(!pushes && s_pushArmed && !pc.node.m_flags);
 AfterRide(.1f);assert(pushes==1 && !damageCalls && !s_pushArmed && s_watch==8);
 fresh();ThrowFrom(sourceVehicle.position,0,420);AfterRide(.3f);assert(pushes==1 && damageCalls==1 && damageTotal==8);
 fresh();ThrowFrom(sourceVehicle.position,0,420,0);onPush=[](){++s_pushGeneration;s_watch=0;};AfterRide(.3f);assert(pushes==1 && !damageCalls && !s_watch);
 fresh();ThrowFrom(sourceVehicle.position,0,420);onDamage=[](){++s_pushGeneration;s_watch=0;};AfterRide(.3f);assert(pushes==1 && damageCalls==1 && !s_watch);
 fresh();playerBank=true;s_cfg.deckPropulsion=false;s_hkProxyID=17;assert(Racing::KnockRider(100,20,101));
 assert(nativeFalls==1&&lastFall.bicycleFall&&lastFall.outcome.kind==VehicleBailout::kRagdoll&&lastFall.outcome.damage==0&&lastFall.retainVehicleMotion&&!s_pushArmed&&!pushes&&!damageCalls);
 fresh();s_cfg.deckPropulsion=false;ThrowFrom(sourceVehicle.position,0,420);
 assert(nativeFalls==1&&lastFall.outcome.damage==8&&!lastFall.retainVehicleMotion&&!s_pushArmed&&!pushes&&!damageCalls);
 puts("PASS native player/NPC dismount/push, game-unit force conversion, immunity, post-stop identity and recovery, player reveal delay, single damage delivery and callback invalidation");
}
'''
with TemporaryDirectory(prefix='race-knock-') as directory:
    cpp=Path(directory)/'test.cpp';exe=Path(directory)/'test'
    cpp.write_text(fixture+tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I',str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
