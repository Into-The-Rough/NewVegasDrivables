"""Exercise the actual impostor hit/retirement path and combined score read."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root=Path(__file__).resolve().parents[1]
source=(root/'drivables/HordeImpostors.cpp').read_text()
grid=source[source.index('\tstatic void BuildGrid('):source.index('\n\t//the costly half') ]
source=source[source.index('\tstatic void Respawn('):source.index('\n\tvoid Add(')]
score=(root/'drivables/Horde.cpp').read_text()
score=score[score.index('\tvoid ChallengeScore('):score.index('\n\tvoid Reset()')]
fixture=r'''
#include <cassert>
#include <cstdio>
#include <functional>
#include <cmath>
#include <vector>
#include "drivables/HordeRecords.h"
#include "drivables/HordeElementPolicy.h"
#include "drivables/HordeWorkBudget.h"
namespace HordeElementPolicy=Drivables::HordeElementPolicy;
namespace HordeRecords=Drivables::HordeRecords;
namespace HordeWorkBudget=Drivables::HordeWorkBudget;
struct NiVector3 {float x=0,y=0,z=0;};
struct Node {bool hidden=false;void Hide(){hidden=true;}};
struct Impostor {Node* node=nullptr;NiVector3 position;float scale=1;bool removed=false;float groundZ=0,heading=0,grip=0;bool clawing=false;HordeElementPolicy::State elements;};
constexpr float kSeparation=48,kGridCell=kSeparation;constexpr unsigned kGridSpan=200;
short s_grid[kGridSpan*kGridSpan],s_next[6000];unsigned s_pairTests=0;
std::vector<Impostor> s_impostors;
struct Params {unsigned obstacleVehicle=0;float obstacleSpeed=0,spawnNear=2600,spawnFar=3800;};
constexpr float kHitSpeed=105,kGhoulMass=60;
unsigned s_squashed=0,hits=0,respawns=0;bool canSpawn=false;
unsigned s_clawing=0;
struct Sprites {void Begin(){}void End(){}} s_sprites,s_elements;
std::function<void()> callback;
bool PickSpawnPoint(float,float,NiVector3& out,float*){++respawns;out={1000,0,0};return canSpawn;}
void Individualise(Impostor&){}
namespace OrganicHits {void Hit(unsigned vehicle,float mass,float speed,const NiVector3& at){assert(vehicle==123&&mass>0&&speed>1.5f&&at.x==5);++hits;if(callback)callback();}}
namespace HordeImpostors {unsigned Squashed(){return s_squashed;}}
struct Global {float data=0;};
using TESGlobal=Global;
Global realKills,waveValue,aliveValue;
struct Globals {Global* kills;Global* wave;Global* alive;}s_globals={&realKills,&waveValue,&aliveValue};
int s_arena=0;bool s_challenge=true;
float Value(Global* g,float fallback){return g?g->data:fallback;}
'''
tests=r'''
int main(){
 Node node;Impostor imp{&node,{5,0,0},1,false,0,0,0,false,{}};Params params;
 assert(!Squish(imp,params,1));params.obstacleVehicle=123;params.obstacleSpeed=105;assert(!Squish(imp,params,1));params.obstacleSpeed=106;assert(!Squish(imp,params,0));assert(!Squish(imp,params,-1));
 assert(Squish(imp,params,1)&&s_squashed==1&&hits==1&&imp.removed&&node.hidden);assert(!Squish(imp,params,1)&&s_squashed==1);
 HordeWorkBudget::Begin(1.f/60);Respawn(imp,params);assert(imp.removed&&node.hidden&&s_squashed==1);assert(!Squish(imp,params,1));
 canSpawn=true;imp.grip=3;imp.clawing=true;HordeWorkBudget::Begin(1.f/60);Respawn(imp,params);assert(!imp.removed&&node.hidden&&imp.position.x==1000&&!imp.clawing&&imp.grip==0);
 imp.position.x=5;callback=[&](){assert(s_squashed==2&&imp.removed&&node.hidden);};assert(Squish(imp,params,.5f)&&s_squashed==2&&hits==2);callback={};
 unsigned before=s_squashed;RemoveBody(imp);assert(s_squashed==before); //promotion is scored by the real actor's death
 realKills.data=12;waveValue.data=2;aliveValue.data=40;unsigned kills=0,wave=0,alive=0;ChallengeScore(kills,wave,alive);assert(kills==14&&wave==3&&alive==40);
 s_squashed=1000001;ChallengeScore(kills,wave,alive);assert(kills==1000000);
 s_squashed=0;realKills.data=0;ChallengeScore(kills,wave,alive);assert(kills==0);
 s_challenge=false;kills=77;ChallengeScore(kills,wave,alive);assert(kills==77);
 s_impostors={imp,imp};s_impostors[0].position={0,0,0};s_impostors[1].position={10,0,0};
 s_impostors[0].removed=s_impostors[1].removed=false;NiVector3 origin;float pushX,pushY;
 BuildGrid(origin);Separate(0,origin,pushX,pushY);assert(pushX<0&&pushY==0);
 RemoveBody(s_impostors[1]);Separate(0,origin,pushX,pushY);assert(pushX==0&&pushY==0);
 BuildGrid(origin);assert(s_next[1]==-1);Separate(0,origin,pushX,pushY);assert(pushX==0&&pushY==0);
 s_squashed=10;s_clawing=2;assert(Wipeout()==1&&s_squashed==11&&s_clawing==0);assert(Wipeout()==0&&s_squashed==11);
 s_impostors[0].removed=false;s_impostors[0].position={0,0,0};s_impostors[1].removed=false;s_impostors[1].position={3000,0,0};
 assert(Element({0,0,0},HordeElementPolicy::Cryo)==1&&s_impostors[0].elements.frost==8&&s_impostors[1].elements.frost==0);
 assert(Element({0,0,0},HordeElementPolicy::Pyro)==1);unsigned killsBefore=s_squashed;
 assert(!Burn(s_impostors[0],2));assert(Burn(s_impostors[0],.5f)&&s_squashed==killsBefore+1);
 assert(!Burn(s_impostors[0],1)&&s_squashed==killsBefore+1);assert(!Squish(s_impostors[0],params,1));
 assert(Wipeout()==1&&s_squashed==killsBefore+2);
 HordeWorkBudget::Begin(1.f/60);Respawn(s_impostors[0],params);assert(!HordeElementPolicy::Active(s_impostors[0].elements)&&s_impostors[0].elements.damage==0);
 HordeWorkBudget::Reset();unsigned attempts=respawns;Respawn(imp,params);assert(imp.removed&&node.hidden&&respawns==attempts);
 HordeWorkBudget::Begin(1.f/60);canSpawn=false;
 for(unsigned i=0;i<HordeWorkBudget::kRespawnsPerFrame+4;++i)Respawn(imp,params);
 assert(respawns-attempts==HordeWorkBudget::kRespawnsPerFrame&&imp.removed&&node.hidden);
 canSpawn=true;attempts=respawns;Respawn(imp,params);assert(imp.removed&&node.hidden&&respawns==attempts);
 HordeWorkBudget::Begin(1.f/60);Respawn(imp,params);assert(!imp.removed&&imp.position.x==1000&&respawns==attempts+1);
 puts("horde squish: hit threshold, direction, one kill, failed respawn, promotion without double count and combined score passed");
}
'''
with TemporaryDirectory(prefix='horde-squish-') as tmp:
    path=Path(tmp)/'squish.cpp';path.write_text(fixture+source+grid+score+tests);exe=Path(tmp)/'squish'
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I',str(root),str(path),str(root/'drivables/HordeWorkBudget.cpp'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
