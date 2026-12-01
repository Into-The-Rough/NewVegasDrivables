"""Check occupant light inheritance for enclosed and exposed rides, and exposed-rider reach."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/VehicleCombat.cpp').read_text()
start = source.index('\tvoid UpdateCombatSurrogate(')
source = source[start:source.index('\n\tvoid ReleaseCombatSurrogate(', start)]
config = (root / 'drivables/Config.h').read_text()
policy = '\n'.join(line for line in config.splitlines()
                   if 'inline bool HasExposed' in line)
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
struct Config {
 bool livingMount=false,bicycle=false,humanPowered=false,hoverBike=false;
 bool standingRider=false,openCab=false;
} s_cfg;
struct {bool combatTarget=true;} s_cfgGlobal;
struct BaseProcess {
 float light=0; unsigned writes=0;
 float GetLightAmount(){return light;}
 void SetLightAmount(float value){light=value;++writes;}
};
struct TESObjectREFR {};
struct Actor {unsigned refID=42;BaseProcess* baseProcess=nullptr;};
struct PlayerCharacter : Actor {static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* playerPtr=&player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return playerPtr;}
bool s_surrogateUpdating=false,s_surrogateResetting=false;
struct SurrogateUpdateScope {};
struct {float backoff=0,seatWait=0;unsigned candidate=1;} s_surrogate;
struct Candidate {bool published=false;struct {unsigned id=99;} hull;} candidate;
struct {Candidate* Find(unsigned){return &candidate;}} s_surrogateLedger;
Actor proxy;Actor* active=&proxy;
unsigned maintained=0;
Actor* MaintainSurrogate(decltype(s_surrogate)&,TESObjectREFR*,Actor*,unsigned,float){++maintained;return active;}
using UInt32=unsigned;
constexpr unsigned kPassengerCapacity=3;
unsigned watchedOccupant=0,reaches=0,mirrors=0,released=0,proxies=0;
unsigned s_combatProxyCount=0;
namespace Surrogate {constexpr float kSeatGrace=5.0f;}
bool seated=false;
bool SeatedIn(Actor* rider,TESObjectREFR*){return rider && rider==&player && seated;}
void ReleaseSurrogateRef(decltype(s_surrogate)& state,const char*){state={};state.candidate=0;++released;}
namespace CombatTargetWatch {
 unsigned watched=0;
 void ClearPlayerRiders(){watched=0;}
 void WatchPlayerRiders(Actor* const*,UInt32 count){watched=count;}
}
Actor* ResolveActor(UInt32 id){return id==player.refID?&player:nullptr;}
float HullCombatRadius(TESObjectREFR*,bool authored){assert(authored);return 120.0f;}
namespace MountLineOfSight {
 void WatchCarTarget(unsigned,unsigned){}
 void WatchCarOccupant(unsigned id,unsigned){watchedOccupant=id;}
 void WatchCarRiders(const unsigned*,unsigned){}
}
UInt32 RideOccupants(PlayerCharacter* pc,UInt32* refs){if(!pc)return 0;refs[0]=pc->refID;return 1;}
void ApplyPlayerReach(float radius){assert(radius==120.0f);++reaches;}
void MirrorOccupantDetection(Actor* actor,PlayerCharacter*,float){assert(actor==&proxy);++mirrors;}
void UpdateCombatProxy(Actor* actor,float){assert(actor==&proxy);++proxies;}
'''
tests = r'''
int main(){
 BaseProcess targetLight,occupantLight;
 proxy.baseProcess=&targetLight;player.baseProcess=&occupantLight;
 auto update=[] {UpdateCombatSurrogate(nullptr,0.016f,false);};
 for(float light:{0.0f,12.5f,50.0f,100.0f}){
  occupantLight.light=light;update();assert(targetLight.light==light);
 }
 //native darkness stays dark; invalid samples cannot poison the detection input
 unsigned before=targetLight.writes;
 for(float light:{-1.0f,101.0f,INFINITY,NAN}){occupantLight.light=light;update();}
 assert(targetLight.writes==before && occupantLight.writes==0);
 occupantLight.light=75;
 assert(!reaches && !watchedOccupant);
 for(bool Config::* flag:{&Config::openCab,&Config::livingMount,&Config::bicycle,
    &Config::humanPowered,&Config::hoverBike,&Config::standingRider}){
  s_cfg={};s_cfg.*flag=true;targetLight.light=0;update();
  assert(targetLight.writes==++before && targetLight.light==75 && reaches==1 && watchedOccupant==player.refID);
  reaches=0;
 }
 s_cfg={};update();assert(targetLight.writes==++before && !reaches && !watchedOccupant);
 active=nullptr;update();assert(targetLight.writes==before);active=&proxy;
 s_surrogateResetting=true;update();s_surrogateResetting=false;
 s_surrogateUpdating=true;update();s_surrogateUpdating=false;
 s_cfgGlobal.combatTarget=false;update();s_cfgGlobal.combatTarget=true;
 playerPtr=nullptr;update();playerPtr=&player;
 player.baseProcess=nullptr;update();player.baseProcess=&occupantLight;
 proxy.baseProcess=nullptr;update();proxy.baseProcess=&targetLight;
 assert(targetLight.writes==before);
 update();assert(targetLight.writes==before+1 && targetLight.light==75);
 assert(CombatTargetWatch::watched==1);
 //a rider paired into its seat is the target: the surrogate retires, queued redirects drop, the rider keeps the reach
 s_cfg={};s_cfg.openCab=true;seated=true;s_surrogate.candidate=7;s_combatProxyCount=4;
 unsigned kept=maintained,writes=targetLight.writes;reaches=0;
 update();
 assert(released==1 && !s_surrogate.candidate && !s_combatProxyCount && reaches==1);
 assert(maintained==kept && targetLight.writes==writes && !CombatTargetWatch::watched);
 assert(s_surrogate.seatWait==Surrogate::kSeatGrace);
 //losing the seat after it was reached spawns the surrogate again at once
 seated=false;UpdateCombatSurrogate(nullptr,0.016f,true);assert(maintained==kept+1);
 //a ride that will seat its rider waits out the grace for the pairing, then falls back to the surrogate
 s_surrogate={};kept=maintained;
 for(int i=0;i<300;++i)UpdateCombatSurrogate(nullptr,0.016f,true);
 assert(maintained==kept && !CombatTargetWatch::watched);
 for(int i=0;i<20;++i)UpdateCombatSurrogate(nullptr,0.016f,true);
 assert(maintained>kept && s_surrogate.seatWait>=Surrogate::kSeatGrace);
 //a ride that seats nobody never waits
 s_surrogate={};kept=maintained;update();assert(maintained==kept+1);
 std::puts("car detection light: native range, darkness, invalid samples, exposed policies share the light and keep the reach, teardown, seated riders and the seat grace passed");
}
'''
with TemporaryDirectory(prefix='car-detection-light-') as directory:
    path = Path(directory)
    (path / 'harness.cpp').write_text(fixture + policy + source + tests)
    subprocess.run(['g++', '-std=c++20', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-no-pie', str(path / 'harness.cpp'),
                    '-o', str(path / 'harness')], check=True)
    subprocess.run([str(path / 'harness')], check=True)
