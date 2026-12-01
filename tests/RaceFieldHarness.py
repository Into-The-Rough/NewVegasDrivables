"""exercise production eight-racer save/load and grid placement with engine I/O stubbed."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root/'drivables/Racing.cpp').read_text()

def function(name):
    start = re.search(r'\b(?:void|unsigned) '+name+r'\([^;{}]*\)\s*\{', source).start()
    brace = source.index('{', start)
    depth = 1
    for end in range(brace+1, len(source)):
        depth += (source[end]=='{')-(source[end]=='}')
        if not depth: return source[start:end+1]
    raise AssertionError(name)

capacity = re.search(r'constexpr unsigned kOwnedRaceRefs\s*=[^;]+;', source).group()
grid = re.search(r'unsigned slot\s*=.*?float lateral\s*=[^;]+;', source, re.S).group()
fixture = r'''
#include "dynamics/RaceCore.h"
#include "drivables/RepconnArenaRace.h"
#include <cassert>
#include <cstring>
#include <vector>
#include <cstdint>
#include <cstdio>
using UInt32=std::uint32_t;
using namespace RaceCore;
using namespace Drivables;
enum VehicleKind : unsigned { InvalidVehicle, Cars, Bicycles, Horses };
struct NVSESerializationInterface;
namespace RaceParkedVehicles {void Save(NVSESerializationInterface*){}}
struct Owned {UInt32 id=0,base=0;};
struct Racer {UInt32 vehicle=0,base=0,driver=0,driverBase=0;bool owned=false;};
struct TESForm {UInt32 refID=0;};
struct TESObjectREFR : TESForm {TESForm* baseForm=nullptr;};
TESObjectREFR* Ref(UInt32){return nullptr;}
Racer s_racers[kRacers];
UInt32 s_retiringLoans[kRacers]{};
unsigned s_retiringCount=0;
unsigned s_entrants=kRacers;
UInt32 playerVehicle=0;
UInt32 GetPlayerVehicle(){return playerVehicle;}
template<class... A>void Log(const char*,A...){}
struct NVSESerializationInterface {
 std::vector<unsigned char> bytes;unsigned offset=0;UInt32 version=0;
 bool OpenRecord(UInt32 tag,UInt32 v){assert(tag=='DRRC');version=v;return true;}
 void WriteRecordData(const void* p,unsigned n){auto b=(const unsigned char*)p;bytes.insert(bytes.end(),b,b+n);}
 void WriteRecord32(UInt32 v){WriteRecordData(&v,4);}
 unsigned ReadRecordData(void* p,unsigned n){if(offset+n>bytes.size())return 0;memcpy(p,bytes.data()+offset,n);offset+=n;return n;}
 UInt32 ReadRecord32(){UInt32 v=0;ReadRecordData(&v,4);return v;}
 bool ResolveRefID(UInt32 id,UInt32* out){*out=id;return id!=0;}
};
'''
tests = r'''
int main(){
 static_assert(kRacers==8);
 for(unsigned i=0;i<kRacers;++i)s_racers[i]={100+i,1000+i,i?200+i:0,i?2000+i:0,true};
 NVSESerializationInterface saved;Save(&saved);
 assert(saved.version==1 && saved.bytes.size()==4+15*sizeof(Owned));
 Load(&saved,1,(UInt32)saved.bytes.size());assert(s_cleanupCount==15);
 for(unsigned i=0;i<s_cleanupCount;++i){
  assert(s_loadCleanup[i].id && s_loadCleanup[i].base);
  for(unsigned j=0;j<i;++j)assert(s_loadCleanup[i].id!=s_loadCleanup[j].id);
 }
 assert(s_loadCleanup[14].id==207);
 playerVehicle=100;NVSESerializationInterface mounted;Save(&mounted);
 assert(mounted.bytes.size()==4+15*sizeof(Owned));
 Load(&mounted,1,(UInt32)mounted.bytes.size());
 assert(s_cleanupCount==15 && s_loadCleanup[0].id==playerVehicle);
 NVSESerializationInterface old;old.WriteRecord32(7);
 for(unsigned i=0;i<7;++i){Owned ref{10+i,20+i};old.WriteRecordData(&ref,sizeof ref);}
 Load(&old,1,(UInt32)old.bytes.size());assert(s_cleanupCount==7);
 NVSESerializationInterface legacy;legacy.WriteRecord32(15);
 for(unsigned i=0;i<15;++i){Owned ref{30+i,60+i};legacy.WriteRecordData(&ref,sizeof ref);}
 Load(&legacy,1,(UInt32)legacy.bytes.size());assert(s_cleanupCount==15 && s_loadCleanup[14].id==44);
 NVSESerializationInterface bad;bad.WriteRecord32(kOwnedRaceRefs+1);
 Load(&bad,1,4+(kOwnedRaceRefs+1)*sizeof(Owned));assert(!s_cleanupCount);
 saved.offset=0;Load(&saved,1,(UInt32)saved.bytes.size()-1);assert(!s_cleanupCount);
 saved.offset=0;Load(&saved,2,(UInt32)saved.bytes.size());assert(!s_cleanupCount);
 float positions[kRacers][2];
 for(unsigned i=0;i<kRacers;++i){gridPosition(i,positions[i][0],positions[i][1]);
  assert(positions[i][0]<0 && positions[i][0]>=-6000);
  for(unsigned j=0;j<i;++j)assert(fabs(positions[i][0]-positions[j][0])>=1200 || fabs(positions[i][1]-positions[j][1])>=700);
 }
 for(s_entrants=2;s_entrants<=kRacers;++s_entrants){
  s_cleanupCount=0;
  playerVehicle=100;NVSESerializationInterface field;Save(&field);
  assert(field.bytes.size()==4+(2*s_entrants-1)*sizeof(Owned));
  Load(&field,1,(UInt32)field.bytes.size());assert(s_cleanupCount==2*s_entrants-1);
  NVSESerializationInterface pending;Save(&pending);
  assert(pending.bytes==field.bytes);
  for(unsigned i=0;i<s_entrants;++i){gridPosition(i,positions[i][0],positions[i][1]);
   for(unsigned j=0;j<i;++j)assert(fabs(positions[i][0]-positions[j][0])>=1200 || fabs(positions[i][1]-positions[j][1])>=700);
  }
 }
 puts("PASS selectable 2 through 8 entrants, eight unique grid positions, all fifteen owned refs round-trip, legacy 15-ref saves, mounted loan persistence, pending cleanup deduplication, old saves, invalid size/version bounds");
}
'''
with TemporaryDirectory(prefix='race-field-') as tmp:
    cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test'
    grid=re.sub(r'float (distance|lateral)\s*=', r'\1 =', grid)
    cpp.write_text(fixture+capacity+'\nOwned s_loadCleanup[kOwnedRaceRefs];unsigned s_cleanupCount=0;\n'+function('CollectLoans')+function('Save')+function('Load')+
                   '\nvoid gridPosition(unsigned i,float& distance,float& lateral,VehicleKind grid=Cars,bool buggyCourse=false,bool kartCourse=false){'+grid+'}\n'+tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-Wno-multichar','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
