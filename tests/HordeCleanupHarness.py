"""Run the actual horde retirement loop with callbacks that reenter or reset the world."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import re
root=Path(__file__).resolve().parents[1]
source=(root/'drivables/Horde.cpp').read_text()
def function(name):
 match=re.search(r'(?m)^\t(?:static )?[^\n]+\b'+name+r'\([^;\n]*\)\s*\n\t\{',source)
 assert match,name
 start=match.start();opening=source.index('{',match.start());depth=1;end=opening+1
 while depth:
  depth+=(source[end]=='{')-(source[end]=='}');end+=1
 return source[start:end]+'\n'
body='\n'.join(function(name) for name in ('Stop','StopChallenge','StartChallenge','Reset'))
fixture=r'''
#include <cassert>
#include <cstdio>
#include <vector>
#include <functional>
using UInt32=unsigned;
constexpr unsigned kFormType_Creature=7;
struct TESForm {unsigned typeID=7;};
struct Actor:TESForm {bool deleted=false;bool IsDeleted(){return deleted;}};
struct Global {float data=0;};
struct Globals {Global* active;Global* alive;Global* kills;Global* wave;};
unsigned s_epoch=0,s_runSerial=0;bool s_challenge=false,s_stopping=false;int s_arena=0;
std::vector<unsigned> s_ghouls;
Global active,alive,kills,wave;Globals s_globals={&active,&alive,&kills,&wave};
float s_waveTime=0,s_tick=0,s_statusTimer=0,s_clawSound=0,s_swapTokens=0;
float s_clearTime=0;unsigned s_spawned=0,s_recycled=0,s_placeFailures=0;
TESForm* s_world=nullptr;TESForm* s_pool=nullptr;
constexpr float kSwapBurst=3;bool s_lastPlayerValid=false;
Actor actors[4];std::vector<unsigned> retired;std::function<void()> callback,corpsesCallback;
TESForm* LookupForm(unsigned id){return id<4?&actors[id]:nullptr;}
namespace HordeImpostors {unsigned clears=0;bool kept=false;void Clear(bool keep=false){++clears;kept=keep;}}
namespace HordeWorkBudget {unsigned resets=0;void Reset(){++resets;}}
namespace HordeView {unsigned resets=0;void Reset(){++resets;}}
namespace HordePerformance {void Reset(){}}
namespace HordeDiagnostics {bool active=false;void SetActive(bool value){active=value;}void Reset(){active=false;}}
namespace HordeCorpses {
 unsigned clears=0,resets=0;
 void Clear(){++clears;if(corpsesCallback){auto call=corpsesCallback;corpsesCallback={};call();}}
 void Reset(){++resets;}
}
struct Cell {TESForm* worldSpace;};
struct PlayerCharacter {Cell* parentCell;static PlayerCharacter* GetSingleton();};
Cell cell;PlayerCharacter player{&cell};unsigned singletonCalls=0,resolveCalls=0;
PlayerCharacter* PlayerCharacter::GetSingleton(){++singletonCalls;return &player;}
int ArenaForWorld(TESForm*){return 0;}
bool Resolve(int){++resolveCalls;s_globals={&active,&alive,&kills,&wave};return true;}
namespace HordeExperience {bool InitHooks(){return true;}}
void SafeDeleteSpawnedRef(Actor* a){
 assert(!s_challenge && active.data==0 && alive.data==0 && s_ghouls.empty());
 retired.push_back(unsigned(a-actors));
 if(callback){auto call=callback;callback={};call();}
}
'''
tests=r'''
int main(){
 s_challenge=true;active.data=2;alive.data=2;s_ghouls={0,1};callback=[](){StopChallenge();};StopChallenge();
 assert((retired==std::vector<unsigned>{0,1}) && s_swapTokens==3 && !s_lastPlayerValid);
 assert(!HordeImpostors::kept);
 retired.clear();s_ghouls={0,1};callback=[](){++s_epoch;};StopChallenge();assert((retired==std::vector<unsigned>{0}));
 retired.clear();actors[1].deleted=true;actors[2].typeID=3;s_ghouls={0,1,2,99};StopChallenge();assert((retired==std::vector<unsigned>{0}));
 retired.clear();s_arena=1;s_ghouls={0};StopChallenge();assert(retired.empty() && s_ghouls.size()==1);
 assert(!s_stopping);
	unsigned clears=HordeImpostors::clears;s_arena=-1;StopChallenge();
	assert(HordeImpostors::clears==clears+1&&!HordeImpostors::kept);

 s_arena=0;s_ghouls={0};s_waveTime=7;s_lastPlayerValid=false;
 unsigned epoch=s_epoch;
 corpsesCallback=[](){assert(s_stopping);Reset();s_waveTime=99;s_lastPlayerValid=true;};
 StopChallenge();
 assert(retired.empty() && s_epoch==epoch+1 && s_arena==-1 && s_ghouls.empty());
 assert(s_waveTime==99 && s_lastPlayerValid && !s_stopping && HordeCorpses::resets==1);

 s_arena=0;s_globals={&active,&alive,&kills,&wave};s_ghouls={0};
 unsigned gets=singletonCalls,resolves=resolveCalls,run=s_runSerial;
 corpsesCallback=[](){assert(s_stopping && !StartChallenge());};
 callback=[](){assert(s_stopping && !StartChallenge());StopChallenge();};
 StopChallenge();
 assert((retired==std::vector<unsigned>{0}) && !s_stopping);
 assert(singletonCalls==gets && resolveCalls==resolves && s_runSerial==run && !s_challenge);
 assert(StartChallenge() && s_challenge && active.data==2 && s_runSerial==run+1);
 assert(HordeImpostors::kept);
 StopChallenge();assert(!HordeImpostors::kept);
 puts("horde cleanup: snapshots, reentry, reset at corpse boundary, blocked restart and invalid refs passed");
}
'''
with TemporaryDirectory(prefix='horde-cleanup-') as tmp:
 p=Path(tmp)/'cleanup.cpp';p.write_text(fixture+body+tests);exe=Path(tmp)/'cleanup'
 subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
