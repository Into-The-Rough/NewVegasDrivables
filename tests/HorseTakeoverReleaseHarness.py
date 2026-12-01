"""Run the production NPC release and horse takeover bridge through callback invalidation."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
root=Path(__file__).resolve().parents[1]
core=(root/'Drivables.cpp').read_text()
def block(signature):
    start=core.index(signature);brace=core.index('{',start);end=brace+1;depth=1
    while depth:
        depth+=(core[end]=='{')-(core[end]=='}');end+=1
    return core[start:end]
release=block('static void AiNpcEnd(bool restoreWeapon)')
bridge=block('bool HorseTakeoverAccess::Release(')
fixture=r'''#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <string>
#include <functional>
using UInt32=unsigned;using UInt8=unsigned char;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiNode {void SetHidden(bool){}};
struct TESForm {unsigned typeID=0;bool IsActor(){return true;}};
struct TESObjectREFR:TESForm{};
struct Actor:TESObjectREFR {bool dead=false;NiNode* GetRefNiNode(){return nullptr;}bool GetDead(){return dead;}} npc;
constexpr unsigned kFormType_TESObjectREFR=1,kMaxAiSessions=8,kEnd_Robbed=7;
unsigned generation=1,reset=0,placed=0,normal=0,released=0,fallReset=0,seatReleases=0;bool forced=true,active=false,positionValid=true,live=true,seatAlive=false;
std::string fail;std::function<void()> reentry;
void Trip(const char* at){if(fail==at)++generation;}
struct Npc {unsigned id=20;unsigned RefID(){return id;}Actor* OwnedActor(){return &npc;}Actor* Resolve(){return live?&npc:nullptr;}void ReleaseProtection(const char*){Trip("protection");}void Reset(){id=0;++reset;}};
struct Config{};
struct Bank {bool driving=true,aiDriving=true;unsigned vehRefID=10;Npc aiNpc;bool aiMountRight=false;unsigned rideEndReason=0;struct {float clipSeconds=0;} aiStop;} s_aiSessions[kMaxAiSessions],*s_cur=&s_aiSessions[0];
#define s_aiNpc (s_cur->aiNpc)
#define s_vehRefID (s_cur->vehRefID)
#define s_cycleAPGeneration ::generation
TESObjectREFR vehicle;TESObjectREFR* ResolveVehicleRef(){return &vehicle;}
void ReleaseSeatBody(Actor* body,TESObjectREFR* veh,bool alive){assert(body==&npc&&veh==&vehicle);seatAlive=alive;++seatReleases;s_aiNpc.Reset();}
Config s_cfg;NiVector3 s_prevPos;float s_heading=0;
struct BankScope {Bank* old;BankScope(Bank* b):old(s_cur){s_cur=b;}~BankScope(){s_cur=old;}};
namespace RideContinuation {struct Token{unsigned generation=0;};Token Capture(Actor*){return {::generation};}bool Current(Token t){return t.generation==::generation;}}
namespace HorseTakeover {bool Releasing(unsigned,unsigned){return forced;}bool ReleasePosition(Actor*,NiVector3& p){p={5,6,100};return positionValid;}void Released(unsigned,unsigned){++released;}bool WasReleased(unsigned,unsigned){return released;}}
namespace HorseTakeoverAccess {bool Release(unsigned,uint32_t,uint32_t);}
namespace MountProxyPair {void Unbind(unsigned){}}
namespace SealedCab {void Unseal(unsigned,Actor*,const char*){}}
void ClearRobPrompt(unsigned){}bool IsAiBank(Bank*){return true;}
bool AiRiderActive(unsigned){return active;}int AiRider(unsigned){return 0;}void StopBicycleRider(int,Actor*){Trip("bike");}void SetAiRiderActive(unsigned,bool){}
namespace DeckAnim {struct Rider{};void End(Rider&,Actor*){Trip("deck");}}DeckAnim::Rider s_deckAnim;
namespace CycleAnim {struct Rider{};void End(Rider&,Actor*){Trip("cycle");}}CycleAnim::Rider s_cycleAnim;
void StopSeatedRider(Actor*,bool){Trip("idle");}bool HasExposedRider(Config){return true;}
alignas(float) UInt8 controller[0x600];UInt8* GetCharCtrl(Actor*){return controller;}
TESForm* LookupForm(unsigned){return nullptr;}
namespace AiRideEnd {struct Exit{NiVector3 at;float yaw=0;bool stood=true;};Exit Place(Actor*,TESObjectREFR*,Config,NiVector3,float,bool,bool){++normal;return {{1,2,3},4,true};}}
NiVector3 last;void TeleportActor(Actor*,NiVector3 p){last=p;++placed;Trip("place");}
void SetAngleZ(Actor*,float,float,float){}void ResetFallTime(Actor*,UInt8*){++fallReset;}void Log(const char*,...){}
'''
tail=r'''
void StopDriving(bool,bool,bool){++generation;AiNpcEnd(true);if(!reset)return;s_cur->driving=s_cur->aiDriving=false;s_cur->vehRefID=0;if(reentry)reentry();}
'''
tests=r'''
void Seed(){generation=1;reset=placed=normal=released=fallReset=seatReleases=0;forced=true;active=false;positionValid=true;live=true;npc.dead=false;seatAlive=false;fail.clear();reentry={};for(auto& b:s_aiSessions)b={};s_cur=&s_aiSessions[0];}
int main(){
 Seed();AiNpcEnd(true);assert(reset==1&&released==1&&placed==1&&!normal&&last.z==100&&fallReset==1);
 Seed();forced=false;AiNpcEnd(true);assert(reset==1&&!released&&placed==1&&normal==1&&last.z==3&&!seatReleases);
 //a rider that died in the saddle leaves through the seat body release, never the living stand-up
 Seed();live=false;npc.dead=true;AiNpcEnd(true);assert(seatReleases==1&&!seatAlive&&reset==1&&released==1&&!placed&&!normal);
 Seed();forced=false;live=false;AiNpcEnd(true);assert(seatReleases==1&&seatAlive&&reset==1&&!released&&!placed&&!normal);
 for(const char* at:{"protection","deck","cycle","idle","place"}){Seed();fail=at;AiNpcEnd(true);assert(!reset&&!released);if(fail!="place")assert(!placed);}
 Seed();active=true;fail="bike";AiNpcEnd(true);assert(!reset&&!released&&!placed);
 Seed();positionValid=false;AiNpcEnd(true);assert(!reset&&!released&&!placed);
 Seed();assert(HorseTakeoverAccess::Release(0,10,20));assert(s_cur->rideEndReason==kEnd_Robbed);
 Seed();assert(!HorseTakeoverAccess::Release(8,10,20));assert(!reset);
 Seed();assert(!HorseTakeoverAccess::Release(0,11,20));assert(!reset);
 Seed();reentry=[](){++generation;};assert(!HorseTakeoverAccess::Release(0,10,20));
 Seed();reentry=[](){s_cur->driving=true;s_cur->vehRefID=99;};assert(!HorseTakeoverAccess::Release(0,10,20));assert(s_cur->vehRefID==99);
 puts("PASS horse release: saddle placement, normal exit, dead or lost rider, interrupted cleanup and replaced ride");
}
'''
with TemporaryDirectory(prefix='horse-release-') as directory:
    path=Path(directory)/'test.cpp';path.write_text(fixture+'\n'+release+'\n'+tail+'\n'+bridge+'\n'+tests)
    for name,flags in [('release',['-O2']),('sanitised',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer'])]:
        binary=Path(directory)/name
        subprocess.run(['g++','-std=c++17',*flags,str(path),'-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True)
