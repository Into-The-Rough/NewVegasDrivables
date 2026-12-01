"""Exercise actual scheduler wiring, rider combat semantics and save latches."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
ROOT=Path(__file__).resolve().parents[1]
production='\n'.join(line for line in (ROOT/'drivables/HorseDroppings.cpp').read_text().splitlines() if not line.startswith('#include'))
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <map>
#include <vector>
#include <functional>
#include "drivables/HorseDroppings.h"
#include "drivables/HorseDroppingsPolicy.h"
using UInt32=unsigned;
unsigned GetTickCount(){return 123;}
void Log(const char*,...){}
struct TESForm {unsigned refID=0;bool IsActor(){return true;}};
struct Cell {unsigned refID=10;} cell;
struct Actor:TESForm {
 TESForm* baseForm=this;Cell* parentCell=&cell;bool combat=false,dead=false,disabled=false,loaded=true,inWater=false,isSwimming=false;
 bool IsDeleted(){return false;}bool GetDisabled(){return disabled;}bool GetDead(){return dead;}void* GetRefNiNode(){return loaded?this:nullptr;}
 bool IsInCombat(bool){return combat;}
};
struct PlayerCharacter:Actor {bool pcInCombat=false;static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;}};
std::map<unsigned,TESForm*> forms;
unsigned requests=0,observedRider=0;bool safe=true,busy=false;
std::function<void()> onRequest;
namespace HorseMount {
 struct ReactionRide{unsigned rider=0;};ReactionRide ReactionState(unsigned){return {observedRider};}
 bool CanCrap(Actor*){return safe;}
}
namespace Drivables {
 struct Config{float horseDroppingsMinSeconds=240,horseDroppingsMaxSeconds=480;};Config s_cfgGlobal;
 TESForm* LookupForm(unsigned id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
 namespace HorseAppearance {bool IsBase(unsigned){return true;}}
 namespace HorseCrap {bool Busy(unsigned){return busy;}bool Request(Actor*){++requests;busy=true;if(onRequest)onRequest();return true;}}
}
struct NVSESerializationInterface {
 std::vector<unsigned char> bytes;unsigned cursor=0;
 bool OpenRecord(unsigned type,unsigned version){assert(type=='HDRP'&&version==1);bytes.clear();return true;}
 void WriteRecordData(const void* p,unsigned size){auto* b=(const unsigned char*)p;bytes.insert(bytes.end(),b,b+size);}
 void WriteRecord32(unsigned v){WriteRecordData(&v,4);}
 unsigned ReadRecordData(void* p,unsigned size){assert(cursor+size<=bytes.size());memcpy(p,bytes.data()+cursor,size);cursor+=size;return size;}
 unsigned ReadRecord32(){unsigned v;ReadRecordData(&v,4);return v;}
 bool ResolveRefID(unsigned from,unsigned* to){*to=from;return true;}
};
'''
tests=r'''
using namespace Drivables::HorseDroppings;
void WinNext(){for(unsigned seed=1;;++seed){auto r=seed;if(HorseDroppingsPolicy::Percentile(r)<25){s_slots[0].random=seed;return;}}}
void Fresh(Actor& horse){Reset();requests=0;busy=false;safe=true;observedRider=0;horse.combat=false;horse.dead=false;horse.inWater=false;horse.loaded=true;onRequest={};Observe(horse.refID);Update(.1f,true);}
int main(){
 Actor horse,npc;horse.refID=1;npc.refID=2;forms[1]=&horse;forms[2]=&npc;
 auto* player=PlayerCharacter::GetSingleton();player->refID=3;forms[3]=player;
 Fresh(horse);WinNext();observedRider=3;player->pcInCombat=true;assert(!player->IsInCombat(false));
 Update(.1f,false);assert(requests==0);Update(.1f,true);assert(requests==1);
 for(int i=0;i<100;++i){Observe(1);Update(.1f,true);}assert(requests==1);
 NVSESerializationInterface ser;Save(&ser);Reset();Load(&ser,1,ser.bytes.size());busy=false;
 Update(.1f,true);assert(requests==1);assert(s_slots[0].policy.encounter);
 player->pcInCombat=false;for(int i=0;i<81;++i)Update(.1f,true);
 WinNext();player->pcInCombat=true;Update(.1f,true);assert(requests==2);
 Fresh(horse);observedRider=2;WinNext();npc.combat=true;Update(.1f,true);assert(requests==1);npc.combat=false;
 Fresh(horse);WinNext();horse.combat=true;Update(.1f,true);assert(requests==1);
 Fresh(horse);WinNext();safe=false;horse.combat=true;Update(.1f,true);assert(requests==0);
 for(int i=0;i<40;++i)Update(.1f,true);safe=true;Update(.1f,true);assert(requests==0);
 Fresh(horse);WinNext();horse.inWater=true;horse.combat=true;Update(.1f,true);horse.inWater=false;Update(.1f,true);assert(requests==0);
 Fresh(horse);s_slots[0].policy.remaining=0;WinNext();horse.combat=true;Update(.1f,true);assert(requests==1);
 Completed(1);assert(s_slots[0].policy.remaining>=240&&s_slots[0].policy.remaining<=480);
 Fresh(horse);horse.loaded=false;Update(.1f,true);horse.combat=true;horse.loaded=true;WinNext();Update(.1f,true);assert(requests==0);
 Fresh(horse);s_slots[0].policy.remaining=0;onRequest=[]{Reset();};Update(.1f,true);assert(requests==1&&!s_slots[0].id);
 puts("PASS: production scheduler, player-only/AI/horse combat, deduplication, reload, pause, unsafe expiry and callback reset");
}
'''
with TemporaryDirectory() as tmp:
 src=Path(tmp)/'test.cpp';exe=Path(tmp)/'test';src.write_text(fixture+production+tests)
 (ROOT/'build/horse_droppings_fixture.cpp').write_text(src.read_text())
 subprocess.run(['g++','-std=c++17','-fsanitize=address,undefined','-g','-I',str(ROOT),str(src),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
