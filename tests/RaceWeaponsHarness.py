"""Exercise the production attack policy, every original-call chain, and install rollback."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root=Path(__file__).resolve().parents[1]
source=(root/'drivables/RaceWeapons.cpp').read_text()
source='\n'.join(line for line in source.splitlines() if not line.startswith('#include "'))
fixture=r'''
#include "dynamics/RaceCore.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <sys/mman.h>
#define __thiscall
#define __fastcall
using UInt32=uintptr_t;using UInt8=unsigned char;
struct TESForm{UInt32 refID=0;};
struct TESWorldSpace:TESForm{};
struct TESObjectCELL{TESWorldSpace* worldSpace=nullptr;};
struct TESObjectREFR:TESForm{bool actor=false;TESObjectCELL* parentCell=nullptr;TESForm* baseForm=nullptr;bool IsActor(){return actor;}};
struct Actor:TESObjectREFR{bool isTeammate=false;};
struct PlayerCharacter:Actor{static PlayerCharacter* GetSingleton();};
PlayerCharacter player;PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
unsigned attempts=0,writes=0,rollbacks=0,failAt=999;
UInt32 fireSites[]={0x5DA5F8,0x87BA71,0x8BADE9};
UInt32 meleeSites[]={0x87C3EB,0x895C74,0x895C85,0x895C96,0x895DEC,0x895DFD,0x895E0E,0x8BAEDC,0x8BAEED,0x8BAEFE};
UInt32 originals[13]{},patched[13]{};
unsigned calls[13]{};
unsigned slot(UInt32 address){
 for(unsigned i=0;i<3;++i)if(fireSites[i]==address)return i;
 for(unsigned i=0;i<10;++i)if(meleeSites[i]==address)return i+3;
 std::abort();
}
template<unsigned N>void fireOriginal(TESForm* weapon,TESObjectREFR* actor){assert(weapon && actor);++calls[N];}
template<unsigned N>UInt32 meleeOriginal(Actor* actor,UInt8 power,UInt8 apply){assert(actor && power==3 && apply==7);++calls[N+3];return 1000+N;}
void WriteRelCall(UInt32 address,UInt32 target){unsigned i=slot(address);assert(target==originals[i]);patched[i]=target;++rollbacks;}
struct CallDetour{
 UInt32 original=0;
 bool ReplaceCall(UInt32 address,UInt32 target){
  unsigned i=slot(address);if(attempts++==failAt)return false;
  original=originals[i];patched[i]=target;++writes;return true;
 }
 UInt32 GetOverwrittenAddr()const{return original;}
};
template<class... A>void Log(const char*,A...){}
'''
tests=r'''
int main(int argc,char**argv){
 using namespace Drivables::RaceWeapons;
 assert(mmap((void*)0x400000,0x500000,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0)==(void*)0x400000);
 for(auto s:fireSites)*(UInt8*)s=0xE8;for(auto s:meleeSites)*(UInt8*)s=0xE8;
 UInt32 fo[]={(UInt32)fireOriginal<0>,(UInt32)fireOriginal<1>,(UInt32)fireOriginal<2>};
 UInt32 mo[]={(UInt32)meleeOriginal<0>,(UInt32)meleeOriginal<1>,(UInt32)meleeOriginal<2>,(UInt32)meleeOriginal<3>,(UInt32)meleeOriginal<4>,(UInt32)meleeOriginal<5>,(UInt32)meleeOriginal<6>,(UInt32)meleeOriginal<7>,(UInt32)meleeOriginal<8>,(UInt32)meleeOriginal<9>};
 for(unsigned i=0;i<13;++i)patched[i]=originals[i]=i<3?fo[i]:mo[i-3];
 int mode=argc>1?atoi(argv[1]):-1;
 if(mode==13)*(UInt8*)meleeSites[9]=0x90;
 else if(mode>=0)failAt=mode;
 if(mode>=0){
  assert(!InitHooks());for(unsigned i=0;i<13;++i)assert(patched[i]==originals[i]);
  assert(writes==rollbacks);unsigned n=attempts;assert(!InitHooks() && attempts==n);
  if(mode==13)assert(!writes && !attempts);
  return 0;
 }
 assert(InitHooks() && writes==13);assert(InitHooks() && writes==13);
 TESWorldSpace world,other;world.refID=42;other.refID=43;TESObjectCELL here{&world},away{&other};
 UInt32 bases[7]={100,101,102,103,104,105,106};TESForm forms[8];Actor racers[8];
 player.actor=true;player.parentCell=&here;
 Actor companion;companion.actor=true;companion.isTeammate=true;companion.parentCell=&here;
 for(unsigned i=0;i<8;++i){forms[i].refID=100+i;racers[i].actor=true;racers[i].baseForm=&forms[i];racers[i].parentCell=&here;}
 Set(42,bases,7);assert(Blocked(&player) && Blocked(&companion));
 assert(!Blocked(nullptr));TESObjectREFR object;object.parentCell=&here;assert(!Blocked(&object));
 for(unsigned i=0;i<7;++i)assert(Blocked(&racers[i]));assert(!Blocked(&racers[7]));
 player.parentCell=&away;assert(!Blocked(&player));player.parentCell=&here;
 companion.parentCell=nullptr;assert(!Blocked(&companion));companion.parentCell=&here;
 TESForm weapon;
 using FireThunk=void(*)(TESForm*,void*,TESObjectREFR*);
 using MeleeThunk=UInt32(*)(Actor*,void*,UInt8,UInt8);
 for(unsigned i=0;i<13;++i){
  if(i<3){auto hook=(FireThunk)patched[i];hook(&weapon,nullptr,&player);hook(&weapon,nullptr,&companion);hook(&weapon,nullptr,&racers[0]);assert(!calls[i]);hook(&weapon,nullptr,&racers[7]);}
  else{auto hook=(MeleeThunk)patched[i];assert(hook(&player,nullptr,3,7)==0);assert(hook(&companion,nullptr,3,7)==0);assert(hook(&racers[0],nullptr,3,7)==0);assert(!calls[i]);assert(hook(&racers[7],nullptr,3,7)==1000+i-3);}
  assert(calls[i]==1);
 }
 Set(0,nullptr,0);assert(!Blocked(&player) && !Blocked(&companion) && !Blocked(&racers[0]));
 for(unsigned i=0;i<13;++i){
  if(i<3)((FireThunk)patched[i])(&weapon,nullptr,&player);
  else assert(((MeleeThunk)patched[i])(&player,nullptr,3,7)==1000+i-3);
  assert(calls[i]==2);
 }
 Set(42,bases,1);assert(Blocked(&racers[0]) && !Blocked(&racers[1]));
 Set(42,nullptr,999);assert(!Blocked(&racers[0]) && Blocked(&player));
 puts("PASS player/companion/seven drivers, unrelated actors and other worlds, null/type gates, all 13 distinct originals, argument/return preservation, stop reset and smaller fields");
}
'''
with TemporaryDirectory(prefix='race-weapons-') as tmp:
    cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test'
    cpp.write_text(fixture+source+tests)
    subprocess.run(['g++','-std=c++17','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
    for failure in range(14):subprocess.run([str(exe),str(failure)],check=True)
    print('PASS every partial-install failure rolls back; preflight mismatch changes zero sites; no hot reinstall')
