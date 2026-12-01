"""Execute the native cast orchestration with callbacks that delete victims or replace the run."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root/'drivables/Horde.cpp').read_text()
source = source[source.index('\tvoid Element('):source.index('\n\tvoid Wipeout()')]
fixture = r'''
#include <cassert>
#include <cstring>
#include <vector>
#include <functional>
#include <cstdio>
#include "drivables/HordeElementPolicy.h"
namespace HordeElementPolicy=Drivables::HordeElementPolicy;
using UInt32=unsigned;
struct NiVector3 {float x=0,y=0,z=0;};
enum { kFormType_SpellItem=20 };
struct TESForm {unsigned refID=100,typeID=kFormType_SpellItem;};
struct MagicItem {};
struct SpellItem:TESForm {MagicItem magicItem;} spell;
struct MagicTarget {};
struct Actor;
std::vector<unsigned> cast;
std::function<void()> callback;
struct Caster {Actor* owner;void CastSpell(MagicItem*,bool,MagicTarget*,float,bool);};
struct Actor {unsigned id;NiVector3 position;bool dead=false,loaded=true;MagicTarget magicTarget;Caster magicCaster{this};
 bool GetDead(){return dead;}void* GetRefNiNode(){return loaded?this:nullptr;}};
void Caster::CastSpell(MagicItem* item,bool second,MagicTarget* target,float scale,bool last){
 assert(item==&spell.magicItem&&!second&&target==&owner->magicTarget&&scale==1&&!last);
 cast.push_back(owner->id);if(callback){auto copy=callback;copy();}
}
Actor* actors[4]={};
Actor* ResolveGhoul(unsigned id){return id<4?actors[id]:nullptr;}
struct PlayerCharacter {NiVector3 position;static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;}};
int s_arena=0;bool s_challenge=true;unsigned s_epoch=0,s_runSerial=0;
std::vector<unsigned> s_ghouls;
TESForm* LookupForm(unsigned id){return id==100?&spell:nullptr;}
TESForm* FormByEdid(const char* prefix,const char* name){assert(!std::strcmp(prefix,"DrvHorde"));assert(!std::strcmp(name,"CryoSpell")||!std::strcmp(name,"PyroSpell"));return &spell;}
namespace HordeImpostors {unsigned calls=0;unsigned Element(const NiVector3&,HordeElementPolicy::Kind){++calls;return 7;}}
void Log(const char*,...){}
'''
tests = r'''
void Fresh(){for(unsigned i=1;i<4;++i){delete actors[i];actors[i]=new Actor{i,{},false,true,{}};}s_ghouls={1,2,3};cast.clear();callback={};s_challenge=true;spell.typeID=kFormType_SpellItem;}
int main(){
 Fresh();actors[2]->position={0,0,2201};actors[3]->dead=true;Element(HordeElementPolicy::Cryo);assert(cast==std::vector<unsigned>{1});
 Fresh();actors[2]->loaded=false;Element(HordeElementPolicy::Pyro);assert((cast==std::vector<unsigned>{1,3}));
 Fresh();callback=[](){delete actors[2];actors[2]=nullptr;s_ghouls.clear();Element(HordeElementPolicy::Pyro);};Element(HordeElementPolicy::Pyro);assert((cast==std::vector<unsigned>{1,3}));
 Fresh();callback=[](){++s_epoch;s_ghouls.clear();};Element(HordeElementPolicy::Cryo);assert(cast.size()==1);
 Fresh();callback=[](){++s_runSerial;};Element(HordeElementPolicy::Cryo);assert(cast.size()==1);
 Fresh();callback=[](){s_challenge=false;};Element(HordeElementPolicy::Cryo);assert(cast.size()==1);
 Fresh();spell.typeID=0;unsigned before=HordeImpostors::calls;Element(HordeElementPolicy::Pyro);assert(cast.empty()&&HordeImpostors::calls==before);
 Fresh();s_challenge=false;Element(HordeElementPolicy::Pyro);assert(cast.empty());
 for(unsigned i=1;i<4;++i)delete actors[i];
 puts("horde native elements: self-cast contract, radius/height, dead/unloaded actors, wrong forms, deletion, recursion, reset and restart passed");
}
'''
with TemporaryDirectory(prefix='horde-elements-') as tmp:
    cpp = Path(tmp)/'elements.cpp'
    cpp.write_text(fixture+source+tests)
    exe = Path(tmp)/'elements'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie', '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
