"""Native horde wipeout snapshots IDs and tolerates deletion, reset and recursive callbacks."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root=Path(__file__).resolve().parents[1]
source=(root/'drivables/Horde.cpp').read_text()
source=source[source.index('\tvoid Wipeout()'):source.index('\n\tvoid Update(float dt)')]
fixture=r'''
#include <cassert>
#include <cstdio>
#include <cmath>
#include <vector>
#include <functional>
using UInt32=unsigned;
constexpr unsigned kAVCode_Health=16;
bool s_wiping=false,s_challenge=true;int s_arena=0;
unsigned s_epoch=0,s_runSerial=0;
float s_clearTime=0;
std::vector<unsigned> s_ghouls{1,2,3},damaged;
struct PlayerCharacter {static PlayerCharacter* GetSingleton(){static PlayerCharacter p;return &p;}};
struct Actor;std::function<void(Actor*)> callback;
struct ActorHitData {void* projectile=this;};
struct Process {ActorHitData hit;ActorHitData* GetHitData(){return &hit;}};
struct Actor {
 Process process;Process* baseProcess=&process;
 unsigned id=0;bool dead=false;
 struct {float GetActorValue(unsigned av){assert(av==kAVCode_Health);return 200.f;}} avOwner;
 bool GetDead(){return dead;}
 void DamageActorValue(unsigned av,float amount,PlayerCharacter* pc){assert(av==kAVCode_Health&&amount==-1200&&pc);assert(!baseProcess || !baseProcess->hit.projectile);dead=true;damaged.push_back(id);if(callback){auto cb=callback;cb(this);}}
};
Actor* actors[4]{};
Actor* ResolveGhoul(unsigned id){return id<4?actors[id]:nullptr;}
namespace HordeImpostors {unsigned calls=0;unsigned Wipeout(){++calls;return 2000;}}
void Log(const char*,...){}
void Fresh(){for(unsigned i=1;i<4;++i){delete actors[i];actors[i]=new Actor;actors[i]->id=i;}s_challenge=true;s_arena=0;s_ghouls={1,2,3};damaged.clear();callback={};}
'''
tests=r'''
int main(){
 Fresh();actors[2]->baseProcess=nullptr;callback=[](Actor*){s_ghouls.clear();Wipeout();};Wipeout();assert(damaged.size()==3&&HordeImpostors::calls==1&&s_clearTime==3&&!s_wiping);
 Fresh();callback=[](Actor* a){actors[a->id]=nullptr;delete a;};Wipeout();assert(damaged.size()==3);
 Fresh();callback=[](Actor*){++s_epoch;s_ghouls.clear();};Wipeout();assert(damaged.size()==1&&!s_wiping);
 Fresh();callback=[](Actor*){++s_runSerial;s_challenge=true;};Wipeout();assert(damaged.size()==1);
 Fresh();callback=[](Actor*){s_challenge=false;};Wipeout();assert(damaged.size()==1);
 Fresh();actors[2]->dead=true;Wipeout();assert(damaged.size()==2);
 s_challenge=false;unsigned before=HordeImpostors::calls;Wipeout();assert(HordeImpostors::calls==before);
 for(auto a:actors)delete a;
 puts("horde wipeout: snapshot ownership, recursive kill, victim deletion, world reset, restart and dead-actor exclusion passed");
}
'''
with TemporaryDirectory(prefix='horde-wipeout-') as tmp:
    path=Path(tmp)/'wipeout.cpp';path.write_text(fixture+source+tests);exe=Path(tmp)/'wipeout'
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',str(path),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
