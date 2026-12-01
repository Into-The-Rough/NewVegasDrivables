"""Exercise the native activation hook boundary, not a live Havok pose simulation."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root/'drivables/RiderAnim.cpp').read_text()
a = source.index('\tnamespace MotorcycleFootIK\n')
b = source.index('\tnamespace MountedPhysics\n', a)
config = (root/'drivables/Config.h').read_text()
start = config.index('\tinline bool UsesHoverBikeThrusters(')
predicate = config[start:config.index('\n\t}', start) + len('\n\t}')]
code = r'''
#include <cassert>
#include <cstdint>
#define __thiscall
#define __fastcall
using UInt32=uintptr_t;
struct bhkRagdollController {bool held=false,enabled=true,active=true,pending=false;};
unsigned calls=0;bool requested=false;bhkRagdollController* received=nullptr;
int Native(bhkRagdollController* c,bool active){
 ++calls;requested=active;received=c;
 //ida c747d0: the native setter owns activation and the falling-edge cleanup request
 bool previous=c->active;
 if(!c->held)c->active=c->enabled&&active;
 if(previous&&!c->active)c->pending=true;
 return 71;
}
struct CallDetour {
 bool ReplaceCall(UInt32 site,UInt32 target){assert(site==0x8BD38C&&target);return true;}
 UInt32 GetOverwrittenAddr(){return reinterpret_cast<UInt32>(&Native);}
};
void Log(const char*,...){}
struct Actor {bhkRagdollController* ragDollController=nullptr;};
struct PlayerCharacter : Actor {
 static PlayerCharacter* current;
 static PlayerCharacter* GetSingleton(){return current;}
};
PlayerCharacter* PlayerCharacter::current=nullptr;
struct Config {bool bicycle=false,hoverBike=false,motorcycle=false,rotorcraftPresentation=false,vtol=false,fixedWing=false;};
namespace CarAnim {
 struct Rider {bool transition=false;};
 bool TransitionActive(const Rider& r){return r.transition;}
}
struct VehicleSessionState {bool driving=false;Config cfg;bool seatedRiderActive=false,seatedRiderIdleActive=false;
 CarAnim::Rider carAnim;struct {Actor* actor=nullptr;Actor* Resolve() const {return actor;}} aiNpc;};
constexpr UInt32 kMaxAiSessions=2;
VehicleSessionState s_playerSession,s_aiSessions[kMaxAiSessions];
struct BicycleRider {bool motorcycle=false;};
BicycleRider s_player,s_aiRiders[kMaxAiSessions];
namespace PlayerSeat {UInt32 seatRide=0;UInt32 Vehicle(){return seatRide;}}
bool s_aiRiderActive[kMaxAiSessions]={};
using PVOID=void*;
PVOID InterlockedExchangePointer(PVOID volatile* target,PVOID value){PVOID old=*target;*target=value;return old;}
PVOID InterlockedCompareExchangePointer(PVOID volatile* target,PVOID exchange,PVOID comparand){
 PVOID old=*target;if(old==comparand)*target=exchange;return old;}
'''+predicate+source[a:b]+r'''
void Check(bhkRagdollController& c,bool input,bool expected){
 unsigned before=calls;
 assert(MotorcycleFootIK::SetFootActive(&c,nullptr,input)==71);
 assert(calls==before+1&&received==&c&&requested==expected);
}
int main(){
 MotorcycleFootIK::InitHooks();MotorcycleFootIK::InitHooks();
 bhkRagdollController original,replacement,npc;
 PlayerCharacter player{&original};PlayerCharacter::current=&player;
 for(bool driving:{false,true})for(bool motorcycle:{false,true}){
  s_playerSession.driving=driving;s_player.motorcycle=motorcycle;
  Check(original,true,!(driving&&motorcycle));Check(original,false,false);
  Check(npc,true,true);Check(npc,false,false);
 }
 //a passenger's seat refuses the player's foot placement as a driven seat does, an npc's is untouched
 s_playerSession.driving=false;PlayerSeat::seatRide=0x20;
 Check(original,true,false);Check(original,false,false);Check(npc,true,true);
 PlayerSeat::seatRide=0;Check(original,true,true);s_playerSession.driving=true;
 original.active=true;original.pending=false;
 Check(original,true,false);assert(!original.active&&original.pending);
 player.ragDollController=&replacement;
 Check(original,true,true);Check(replacement,true,false);
 //preserve the native hold policy and cleanup; do not force state fields ourselves
 replacement.held=true;replacement.active=true;replacement.pending=false;
 Check(replacement,true,false);assert(replacement.active&&!replacement.pending);
 replacement.held=false;Check(replacement,true,false);assert(!replacement.active&&replacement.pending);
 s_playerSession.driving=false;Check(replacement,true,true);assert(replacement.active);
 s_playerSession.driving=true;s_player.motorcycle=false;Check(replacement,true,true);
 s_player.motorcycle=true;PlayerCharacter::current=nullptr;Check(replacement,true,true);
 PlayerCharacter::current=&player;player.ragDollController=nullptr;Check(replacement,true,true);
 player.ragDollController=&replacement;s_player.motorcycle=false;
 for(bool driving:{false,true})for(bool bicycle:{false,true}){
  s_playerSession.driving=driving;s_playerSession.cfg.bicycle=bicycle;
  Check(replacement,true,!(driving&&bicycle));Check(npc,true,true);
 }
 s_playerSession.cfg={};s_playerSession.cfg.hoverBike=true;s_playerSession.cfg.motorcycle=true;
 replacement.active=true;replacement.pending=false;
 Check(replacement,true,false);assert(!replacement.active&&replacement.pending);
 Check(replacement,false,false);Check(npc,true,true);
 s_playerSession.driving=false;Check(replacement,true,true);assert(replacement.active);
 s_playerSession.driving=true;
 s_playerSession.cfg.rotorcraftPresentation=true;Check(replacement,true,true);
 s_playerSession.cfg.rotorcraftPresentation=false;s_playerSession.cfg.fixedWing=true;Check(replacement,true,true);
 s_playerSession.cfg.fixedWing=false;
 player.ragDollController=&original;
 Check(replacement,true,true);Check(original,true,false);
 replacement.active=true;player.ragDollController=&replacement;
 Check(replacement,true,false);assert(!replacement.active);
 PlayerCharacter::current=nullptr;Check(replacement,true,true);
 PlayerCharacter::current=&player;player.ragDollController=nullptr;Check(replacement,true,true);
 s_playerSession.cfg={};player.ragDollController=&replacement;Check(replacement,true,true);
 for(bool driving:{false,true})for(bool seated:{false,true})
 for(bool idle:{false,true})for(bool transition:{false,true}) {
  s_playerSession.driving=driving;s_playerSession.seatedRiderActive=seated;
  s_playerSession.seatedRiderIdleActive=idle;s_playerSession.carAnim.transition=transition;
  bool suppressed=driving&&seated&&idle&&!transition;
  replacement.active=true;replacement.pending=false;
  Check(replacement,true,!suppressed);
  assert(replacement.pending==suppressed);
  Check(replacement,false,false);Check(npc,true,true);
 }
 s_playerSession.carAnim.transition=false;Check(replacement,true,false);
 player.ragDollController=&original;Check(replacement,true,true);Check(original,true,false);
 s_playerSession.seatedRiderActive=false;Check(original,true,true);
 //an ai bank's seated rider is refused once published, any other npc keeps its feet
 Actor rider{&npc};bhkRagdollController bystander;
 VehicleSessionState& bank=s_aiSessions[1];
 bank.driving=true;bank.seatedRiderActive=true;bank.seatedRiderIdleActive=true;bank.aiNpc.actor=&rider;
 Check(npc,true,true);
 MotorcycleFootIK::PublishAiRiders();
 npc.active=true;npc.pending=false;
 Check(npc,true,false);assert(!npc.active&&npc.pending);
 Check(npc,false,false);Check(bystander,true,true);
 bank.carAnim.transition=true;MotorcycleFootIK::PublishAiRiders();Check(npc,true,true);
 bank.carAnim.transition=false;bank.seatedRiderIdleActive=false;MotorcycleFootIK::PublishAiRiders();Check(npc,true,true);
 s_aiRiderActive[1]=true;s_aiRiders[1].motorcycle=true;MotorcycleFootIK::PublishAiRiders();Check(npc,true,false);
 s_aiRiderActive[1]=false;MotorcycleFootIK::PublishAiRiders();Check(npc,true,true);
 bank.cfg.bicycle=true;MotorcycleFootIK::PublishAiRiders();Check(npc,true,false);
 //the player aboard an ai bank stays with the player's own rule
 player.ragDollController=&npc;bank.aiNpc.actor=&player;s_playerSession.driving=false;
 MotorcycleFootIK::PublishAiRiders();Check(npc,true,true);
 player.ragDollController=&original;bank.aiNpc.actor=&rider;
 MotorcycleFootIK::PublishAiRiders();Check(npc,true,false);
 bank.driving=false;MotorcycleFootIK::PublishAiRiders();Check(npc,true,true);
}
'''
code = '#include <initializer_list>\n'+code
work = root/'build/motorcycle_native_foot'
work.mkdir(parents=True, exist_ok=True)
cpp = work/'activation.cpp'
cpp.write_text(code)
for name, flags in [('activation',['-O2']),('activation_san',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
    exe = work/name
    subprocess.run(['g++','-std=c++17',*flags,str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('mounted native foot activation: bikes and fitted seats, entry/exit, player scope, published ai riders, controller replacement and original chaining PASS')
