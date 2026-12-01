"""Exercise medicine consumption and audio across native callbacks."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
ROOT=Path(__file__).resolve().parents[1]
source='\n'.join(line for line in (ROOT/'drivables/HorseStimpak.cpp').read_text().splitlines() if not line.startswith('#include'))
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <functional>
#include <type_traits>
using UInt32=unsigned;using SInt32=int;
#include "drivables/HorseStimpak.h"
#include "audio/ContextActionAudio.h"
constexpr unsigned kAVCode_PerceptionCondition=0,kAVCode_RightMobilityCondition=5,kAVCode_BrainCondition=6,kFormType_AlchemyItem=40;
struct TESForm{unsigned refID=3,typeID=40;} medicine;
struct TESObjectREFR:TESForm{int count=0;};
struct Actor:TESObjectREFR{
 bool dead=false,deleted=false;float health=30,max=100;
 struct {float limbs[7]={100,100,100,100,100,100,100};float GetActorValue(unsigned code){return limbs[code];}}avOwner;
 bool GetDead(){return dead;}bool IsDeleted(){return deleted;}
} horse;
struct PlayerCharacter:Actor{static PlayerCharacter* GetSingleton();}player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
struct BGSDefaultObjectManager{
 struct{struct{TESForm* Stimpak=&medicine;}asStruct;}defaultObjects;
 static BGSDefaultObjectManager* GetSingleton(){static BGSDefaultObjectManager m;return &m;}
};
unsigned generation=0,cues=0,voices=0,removals=0,restores=0,used=0;
bool removeWorks=true;
std::function<void()>onUse,onRemove,onRestore,onMessage,onSound;
void Fire(std::function<void()>& f){auto copy=f;if(copy)copy();}
float VehicleCurrentHealth(Actor* a){return a->health;}float VehicleBaseHealth(Actor* a){return a->max;}
int RefItemCount(TESObjectREFR* a,TESForm*){return a->count;}
void RefRemoveItem(TESObjectREFR* a,TESForm*,int n){++removals;if(removeWorks)a->count-=n;Fire(onRemove);}
TESForm* LookupForm(unsigned id){return id==medicine.refID?&medicine:nullptr;}
template<size_t N,class...A>void sprintf_s(char(&out)[N],const char* f,A...a){snprintf(out,N,f,a...);}
void Log(const char*,...){}
template<class R,class...A>R ThisCall(unsigned address,Actor* a,A...){
 if constexpr(std::is_same_v<R,bool>){assert(address==0x8C1F80);++used;a->health=80;if(a->count>0)--a->count;Fire(onUse);return true;}
 else{assert(address==0x88B740);++restores;Fire(onRestore);}
}
namespace Drivables{
void CornerMessage(const char*){Fire(onMessage);}
namespace HorseOwnership{const char* DisplayName(Actor*){return "Horse";}}
namespace Hints{void Used(const char*){}}
namespace RideContinuation{struct Token{unsigned generation;};Token Capture(Actor*){return {::generation};}bool Current(Token t){return t.generation==generation;}}
namespace ContextActionAudio{
 void Play(std::uint32_t id,Cue cue){assert(id==1&&cue==Cue::Stimpak);++cues;Fire(onSound);}
 void Acknowledge(std::uint32_t id){assert(id==1);++voices;}
}
}
'''
checks=r'''
using Drivables::HorseStimpak::Use;
void Fresh(){horse={};horse.refID=1;player={};player.refID=2;player.count=3;generation=0;cues=voices=removals=restores=used=0;removeWorks=true;onUse=onRemove=onRestore=onMessage=onSound={};}
int main(){
 Fresh();assert(Use(&horse)&&player.count==2&&cues==1&&voices==1&&restores==7&&used==1);
 Fresh();horse.count=2;assert(Use(&horse)&&horse.count==1&&player.count==3&&removals==0&&cues==1);
 Fresh();horse.health=100;assert(!Use(&horse)&&!cues&&!removals&&!used);
 Fresh();player.count=0;assert(!Use(&horse)&&!cues&&!used);
 Fresh();horse.health=100;horse.avOwner.limbs[2]=0;assert(Use(&horse)&&!used&&removals==1&&cues==1);
 Fresh();removeWorks=false;assert(!Use(&horse)&&!cues&&!restores);
 for(auto* callback:{&onUse,&onRemove,&onRestore}){Fresh();*callback=[]{++generation;};assert(!Use(&horse)&&!cues&&!voices);}
 Fresh();onMessage=[]{++generation;};assert(Use(&horse)&&!cues&&!voices);
 Fresh();onSound=[]{++generation;};assert(Use(&horse)&&cues==1&&!voices);
 Fresh();onRemove=[]{assert(!Use(&horse));};assert(Use(&horse)&&removals==1&&cues==1);
 puts("horse medicine: once-only consumption/audio, full health, no items, failed removal, reentry and callback invalidation passed");
}
'''
with TemporaryDirectory() as temp:
 cpp=Path(temp)/'medicine.cpp';exe=Path(temp)/'medicine';cpp.write_text(fixture+source+checks)
 subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
