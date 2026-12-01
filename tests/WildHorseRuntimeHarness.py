"""Exercise production taming completion and load rollback with callback invalidation."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/WildHorses.cpp').read_text()


def block(signature, source=source):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include "drivables/WildHorsePolicy.h"
#include "drivables/HorseOwnershipPolicy.h"
#include "drivables/WildHorseSites.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
using namespace WildHorsePolicy;
using namespace Drivables::WildHorses;
using UInt32=unsigned;
constexpr unsigned kAVCode_Survival=44;
struct Actor {bool dead=false,disabled=false,combat=false;bool GetDead(){return dead;}bool GetDisabled(){return disabled;}bool IsInCombat(bool){return combat;}} actor;
struct PlayerCharacter {struct AV {float skill=0;float GetActorValue(unsigned){return skill;}} avOwner;static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
static State s_state,s_before;
static HorseOwnershipPolicy::LoadState s_load;
static unsigned s_prefix=0x2B000000,s_epoch=0,s_prompt=0,s_button=255;
static bool s_renamePrevious=false;
static bool s_bound=true,s_loading=false,s_invalid=false,s_beforeInvalid=false,s_placements=true;
static float s_poll=0,days=10;
static unsigned grants=0,messages=0;
static bool resetDuringClaim=false,reenterClaim=false,rejectClaim=false;
static HorseExperiencePolicy::State granted;
static std::string grantedName;
static Actor* Resolve(unsigned,unsigned){return &actor;}
static float Days(){return days;}
static void CornerMessage(const char*){++messages;}
static void Log(const char*,...){}
void FinishTaming(unsigned,bool);
void OnWorldReset(bool);
namespace HorseOwnership {
 HorseOwnershipPolicy::State s_state;
 REPLACE_DEFAULT_NAME
 bool ClaimTamed(unsigned ref,const HorseExperiencePolicy::State& traits,const char* name){
  if(rejectClaim)return false;
  ++grants;granted=traits;grantedName=name;
  if(reenterClaim)FinishTaming(ref,true);
  if(resetDuringClaim)OnWorldReset(false);
  return true;
 }
}
'''

fixture = fixture.replace('REPLACE_DEFAULT_NAME', block('void ReplaceDefaultName(', (ROOT / 'drivables/HorseOwnership.cpp').read_text()))

signatures = ['static unsigned Find(', 'bool Untamed(', 'const char* Name(', 'bool CanTame(', 'void FinishTaming(',
              'void Died(', 'void Forget(', 'static void ResetTransient(', 'void PrepareLoad(',
              'void ClearPersistent(', 'void OnWorldReset(', 'void OnPostLoad(']
code = '\n'.join(block(signature) for signature in signatures)
tests = r'''
void Fresh(){
 HorseOwnership::s_state={};HorseOwnership::s_state.RecordOwned(0x2B000CF3);
 s_load.Reset();s_epoch=0;s_renamePrevious=false;s_loading=s_invalid=s_beforeInvalid=false;s_placements=true;
 actor={};player={};grants=messages=0;resetDuringClaim=reenterClaim=rejectClaim=false;days=10;
 Initialize(s_state,9,days);
 for(auto& horse:s_state.horses)if(horse.profile==kRareProfile)horse.profile=1;
 s_state.horses[kPreviousHorse]={0x2B000CF3,kRareProfile,5,Wild};
 for(unsigned i=0;i<kHerdSlots;++i)if(s_state.horses[i].phase==Pending){s_state.horses[i].phase=Wild;s_state.horses[i].ref=0xFF001000+i;}
}
int main(){
 Fresh();assert(Untamed(0xFF001000));FinishTaming(0xFF001000,false);assert(!grants&&Untamed(0xFF001000));
 FinishTaming(0xFF001000,true);assert(grants==1&&!Untamed(0xFF001000)&&granted.bond==0&&granted.speed==3);
 player.avOwner.skill=0;assert(!Untamed(0xFF001000));
 FinishTaming(0xFF001000,true);assert(grants==1);
 Fresh();player.avOwner.skill=49;FinishTaming(0xFF001004,true);assert(!grants&&Untamed(0xFF001004));
 player.avOwner.skill=50;FinishTaming(0xFF001004,true);assert(grants==1&&!Untamed(0xFF001004));
 Fresh();actor.dead=true;FinishTaming(0xFF001000,true);assert(!grants);
 Fresh();actor.combat=true;FinishTaming(0xFF001000,true);assert(!grants);
 Fresh();s_placements=false;FinishTaming(0xFF001000,true);assert(!grants);
 Fresh();rejectClaim=true;FinishTaming(0xFF001000,true);assert(!grants&&s_state.horses[0].phase==Wild);
 Fresh();reenterClaim=true;FinishTaming(0xFF001000,true);assert(grants==1);
 Fresh();resetDuringClaim=true;FinishTaming(0xFF001000,true);assert(grants==1&&!s_state.seed&&!messages);
 Fresh();assert(!strcmp(Name(0x2B000CF3),"Rare Wild White Horse"));
 s_state.horses[kPreviousHorse]={};s_state.horses[4].profile=kRareProfile;s_state.horses[4].coat=0;
 assert(!strcmp(Name(0xFF001004),"Rare Wild Bay Horse"));
 player.avOwner.skill=99;FinishTaming(0xFF001004,true);assert(!grants);
 player.avOwner.skill=100;FinishTaming(0xFF001004,true);
 assert(grants==1&&grantedName=="Rare Bay Horse"&&!HasWildRare(s_state));
 assert(!strcmp(Name(0xFF001004),"Rare Bay Horse"));
 Fresh();Died(0x2B000CF3);player.avOwner.skill=100;assert(!CanTame(0x2B000CF3));
 FinishTaming(0x2B000CF3,true);assert(!grants&&!Due(s_state,kPreviousHorse,10000));
 Fresh();player.avOwner.skill=100;FinishTaming(0x2B000CF3,true);assert(grantedName=="Rare White Horse");assert(grants==1&&granted.speed==5&&granted.endurance==5&&granted.nerve==5);
 Died(0x2B000CF3);assert(s_state.horses[kPreviousHorse].phase==Tamed&&!Due(s_state,kPreviousHorse,10000));
 Fresh();const State previous=s_state;OnWorldReset(true);PrepareLoad();assert(!s_state.seed&&s_loading);
 OnPostLoad(false);assert(s_state.seed==previous.seed&&!s_loading&&s_state.horses[0].ref==previous.horses[0].ref);
 OnWorldReset(true);PrepareLoad();OnPostLoad(true);assert(!s_state.seed&&!s_loading);
 Fresh();OnWorldReset(true);ClearPersistent(true);OnPostLoad(false);assert(s_state.seed==previous.seed);
 Fresh();s_invalid=true;OnWorldReset(true);PrepareLoad();OnPostLoad(false);assert(s_invalid);
 Fresh();s_renamePrevious=true;s_state.horses[kPreviousHorse].phase=Tamed;
 HorseOwnership::s_state.SetCustomName(0x2B000CF3,"Ghost");OnPostLoad(true);assert(!strcmp(HorseOwnership::s_state.CustomName(0x2B000CF3),"Rare White Horse")&&!s_renamePrevious);
 Fresh();s_renamePrevious=true;s_state.horses[kPreviousHorse].phase=Tamed;
 HorseOwnership::s_state.SetCustomName(0x2B000CF3,"Lucky");OnPostLoad(true);assert(!strcmp(HorseOwnership::s_state.CustomName(0x2B000CF3),"Lucky"));
 Fresh();s_renamePrevious=true;s_state.horses[kPreviousHorse].phase=Tamed;
 HorseOwnership::s_state.SetCustomName(0x2B000CF3,"Ghost");OnPostLoad(false);assert(!strcmp(HorseOwnership::s_state.CustomName(0x2B000CF3),"Ghost")&&!s_renamePrevious);
 Fresh();Forget(0xFF001000);assert(!s_state.horses[0].ref&&s_state.horses[0].phase==Dead);
 assert(!Untamed(0xFF001000));
 std::puts("production wild taming: interruption, thresholds, ownership failure, reentry, death and load rollback passed");
}
'''
with TemporaryDirectory() as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(fixture + code + tests)
    subprocess.run(['g++', '-std=c++17', '-I', str(ROOT), str(path / 'test.cpp'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True)
