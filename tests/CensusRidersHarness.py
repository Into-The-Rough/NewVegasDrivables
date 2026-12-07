"""Exercise production census selection and success bookkeeping with native calls stubbed."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/CensusRiders.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "drivables/CensusRiders.h"
#include "drivables/PlacementCensus.h"
#include "drivables/CensusKinds.h"
using UInt32 = unsigned;
struct NiVector3 {float x=0,y=0,z=0;};
struct TESForm {unsigned refID=1;};
TESForm base, ride;
struct PlayerCharacter {NiVector3 position; static PlayerCharacter* GetSingleton();} player;
bool havePlayer=true,haveBase=true,enabled=true,draws=true;
unsigned world=1, drawCalls=0, tier=1, placement=100;
constexpr int kCivilianKind=0,kNCRKind=1;
int kind=kNCRKind;
PlayerCharacter* PlayerCharacter::GetSingleton(){return havePlayer?&player:nullptr;}
TESForm* LookupForm(unsigned id){return haveBase&&id?&base:nullptr;}
const char* FormFullName(TESForm*){return "ride";}
void Log(const char*,...){}
unsigned GetPrivateProfileIntA(const char*,const char*,unsigned,const char*){return enabled;}
unsigned GetPrivateProfileStringA(const char*,const char*key,const char*value,char*out,unsigned size,const char*){
 return snprintf(out,size,"%s",strcmp(key,"fGroupChance")==0?"1":value);
}
namespace Drivables {
 unsigned SpawnedActorWorld(){return world;}
 namespace Traffic {
  void ResolveVehicles(const char*,std::vector<unsigned>& forms){forms.push_back(2);}
  void ResolveDrivers(const char*list,std::vector<unsigned>& forms){if(*list)forms.push_back(9);}
  unsigned PlayerTier(){return tier;}
  unsigned GroupsNear(){return 0;}
  struct Budgets {unsigned groups=4;};
  Budgets LevelBudgets(){return {};}
  bool SessionBudget(unsigned){return true;}
 }
 namespace RideShares {
  bool allowed=true;
  bool RideAllowed(unsigned){return allowed;}
 }
 namespace PlacementCensus {
  bool Draw(const NiVector3&,float,int,double,Pick*out){
   ++drawCalls;if(!draws)return false;*out={placement,1,kind};return true;
  }
  const char* KindName(int){return "faction";}
 }
 namespace CensusKinds {
  int Count(){return 8;}
  const char* Name(int k){return k==0?"Civilian":"NCR";}
  bool Civilian(int k){return k==kCivilianKind;}
 }
}
'''
checks = r'''
int main(){
 using namespace Drivables;
 using CensusRiders::Plan;
 auto choose=[](Plan& p){return CensusRiders::Choose(3,&p);};
 auto reset=[&]{++world;havePlayer=haveBase=enabled=draws=true;tier=1;placement=100;kind=kNCRKind;
  CensusRiders::ReadSettings("");drawCalls=0;};
 reset();Plan patrol;assert(choose(patrol)&&patrol.world==world&&patrol.placement==100);
 for(unsigned i=0;i<50;++i){Plan retry;assert(choose(retry));}
 CensusRiders::Spawned(patrol);
 unsigned calls=drawCalls;
 for(unsigned i=0;i<50;++i){Plan retry;assert(!choose(retry)&&retry.world==world&&retry.kind==-1);}
 assert(drawCalls==calls);
 for(unsigned i=0;i<2;++i){Plan civilian;assert(!choose(civilian));CensusRiders::Spawned(civilian);}
 assert(drawCalls==calls);
 Plan recent;assert(!choose(recent));assert(drawCalls==calls+1);
 //six intervening successes, including fallback civilians, age out the source
 for(unsigned i=0;i<4;++i){Plan civilian;assert(!choose(civilian));CensusRiders::Spawned(civilian);}
 assert(choose(patrol));
 //a different source becomes eligible once the two civilian slots have succeeded
 CensusRiders::Spawned(patrol);placement=200;
 for(unsigned i=0;i<2;++i){Plan civilian;assert(!choose(civilian));CensusRiders::Spawned(civilian);}
 Plan other;assert(choose(other)&&other.placement==200);
 //load callbacks cannot commit an old plan into the new world's history
 ++world;CensusRiders::Spawned(other);assert(choose(other));
 Plan stale=other;++world;assert(choose(other));CensusRiders::Spawned(stale);assert(choose(other));
 //civilian census choices and no-census fallbacks remain ordinary single riders
 reset();kind=kCivilianKind;tier=4;
 for(unsigned i=0;i<20;++i){Plan p;assert(choose(p)&&p.count==1&&!p.drivers[0]);CensusRiders::Spawned(p);}
 draws=false;Plan fallback;assert(!choose(fallback)&&fallback.world==world);CensusRiders::Spawned(fallback);
 //a group consumes one successful encounter, partial groups still use that same success callback
 reset();tier=4;Plan group;assert(choose(group)&&group.count==3&&group.budget==PopulationRules::kBudgetGroup);
 CensusRiders::Spawned(group);Plan held;assert(!choose(held));CensusRiders::Spawned(held);
 assert(!choose(held));CensusRiders::Spawned(held);placement=200;assert(choose(group));
 reset();haveBase=false;assert(!choose(held)&&held.world==world);haveBase=true;assert(choose(group));
 enabled=false;CensusRiders::ReadSettings("");assert(!choose(held)&&!held.world);
 havePlayer=false;assert(!choose(held)&&!held.world);assert(!CensusRiders::Choose(3,nullptr));
 reset();assert(!CensusRiders::Choose(0,&held)&&!held.world);
 //a faction whose rides the mix turns off walks, a civilian still rides from the encounter pool
 reset();RideShares::allowed=false;assert(!choose(held));
 kind=kCivilianKind;assert(choose(held)&&!held.vehicles[0]);RideShares::allowed=true;
 //a faction-heavy neighbourhood cannot crowd out the civilian pool
 reset();unsigned last[6]={},factions=0,lastFaction=0;
 for(unsigned i=0;i<1200;++i){
  placement=100+(i%5);kind=kNCRKind+(i%3);Plan p;bool selected=choose(p);
  if(selected){
   assert(!factions||i-lastFaction>=3);lastFaction=i;++factions;
   for(unsigned id:last)assert(id!=p.placement);
  }
  last[i%6]=selected?p.placement:0;
  CensusRiders::Spawned(p);
 }
 assert(factions>0&&factions<=400);
 puts("census riders: civilian spacing, recent sources, failed-attempt retries, fallback success, groups and load invalidation PASS");
}
'''
encounters = (ROOT / 'drivables/Encounters.cpp').read_text()
#the census hears of a spawn only once it has succeeded: a rider that set out on a mapped trip, or the ordinary road spawn
#once its column is complete
assert encounters.count('CensusRiders::Spawned(census);') == 1 and encounters.count('CensusRiders::Spawned(c.census);') == 1
trip = encounters.index('CensusRiders::Spawned(census);')
assert encounters.rfind('if (UInt32 rider = RideTrip(', 0, trip) > encounters.index('CensusRiders::Choose(')
assert encounters[trip - 80:trip].rstrip().endswith('if (fromCensus)')
success = encounters.index('CensusRiders::Spawned(c.census);')
assert encounters.index('static UInt32 FinishColumn(') < success < encounters.index('Stamp(quest, slot, c.leaderDriver, c.leaderVeh);', success)
fire = encounters[encounters.index('static UInt32 Fire('):]
assert fire.index('if (!c.spawned) return Refuse(') < fire.index('return FinishColumn(c, quest, slot);') < fire.index('s_column = c;')
assert encounters.index('CensusRiders::Choose(') > encounters.index('static UInt32 Fire(')
with TemporaryDirectory(prefix='census-riders-') as directory:
    cpp = Path(directory) / 'test.cpp'
    cpp.write_text(fixture + source + checks)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
        exe = Path(directory) / 'test'
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-missing-field-initializers',
                        *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
