"""Save wire format, reference remapping, interruption and the shared journey clock."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/JourneyLedger.cpp").read_text()
source = "\n".join(s for s in source.splitlines() if not s.startswith("#include"))
fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <functional>
#include <vector>
#include <initializer_list>
#include "drivables/JourneyLedger.h"
using UInt32=unsigned;
struct NVSESerializationInterface {
 bool (*OpenRecord)(unsigned,unsigned);
 bool (*WriteRecordData)(const void*,unsigned);
 unsigned (*ReadRecordData)(void*,unsigned);
 bool (*ResolveRefID)(unsigned,unsigned*);
};
template<class...T>void Log(const char*,T...){}
std::vector<unsigned char> bytes;unsigned cursor=0;bool remap=true;
std::function<void()> onRead,onResolve;
bool Open(unsigned type,unsigned version){assert(type==Drivables::JourneyLedger::kRecordType&&version==4);bytes.clear();return true;}
bool Write(const void*data,unsigned size){auto*p=(const unsigned char*)data;bytes.insert(bytes.end(),p,p+size);return true;}
unsigned Read(void*data,unsigned size){if(cursor+size>bytes.size())return 0;
 std::memcpy(data,bytes.data()+cursor,size);cursor+=size;
 if(onRead){auto f=onRead;onRead={};f();}return size;}
bool Resolve(unsigned old,unsigned*mapped){if(onResolve){auto f=onResolve;onResolve={};f();}
 *mapped=remap?old+100:0;return remap;}
'''
checks = r"""
int main(){using namespace Drivables::JourneyLedger;
 NVSESerializationInterface api{Open,Write,Read,Resolve};
 Entry e; e.vehicle=1;e.vehicleBase=2;e.rider=3;e.riderBase=4;e.quest=5;e.world=6;e.revision=7;
 e.stage=Stage::Activity;e.progress=800;e.seconds=55;e.direction=1;e.suspended=true;e.handoff=1;e.legs=3;e.markers[0]=40;e.trip=9;e.physicalTrip=4;e.physicalLegs=5;
 assert(Put(0,e)&&Count()==1);Entry second=e;second.vehicle=11;second.rider=13;second.legs=1;second.markers[0]=0;second.markers[1]=41;
 assert(Put(5,second)&&Count()==2&&!Put(kMaxEntries,e));Save(&api);assert(bytes.size()==1+2*68);
 auto saved=bytes;Clear();assert(Count()==0);cursor=0;Load(&api,4,bytes.size());Entry restored;
 assert(Count()==2&&Read(0,restored)&&restored.vehicle==101&&restored.rider==103&&restored.world==106&&restored.revision==7);
 assert(restored.suspended&&restored.handoff==1&&restored.stage==Stage::Activity&&restored.seconds==55&&restored.legs==3);
 assert(restored.markers[0]==140&&restored.markers[1]==0&&restored.trip==9&&restored.physicalTrip==4&&restored.physicalLegs==5);
 assert(Read(1,restored)&&restored.vehicle==111&&restored.rider==113&&restored.legs==1&&restored.markers[1]==141&&!Read(2,restored)&&!Read(kMaxEntries,restored));
 //a version 3 record has no leg stood on, the pair stands on the leg it is riding
 bytes.assign(saved.begin(),saved.begin()+1+63);bytes.insert(bytes.end(),saved.begin()+1+68,saved.begin()+1+68+63);
 cursor=0;Load(&api,3,bytes.size());assert(Count()==2&&Read(0,restored)&&restored.trip==9&&restored.physicalTrip==9&&restored.physicalLegs==3);
 cursor=0;Load(&api,3,bytes.size()+5);assert(!Count());
 //older single-entry records load as one journey with one leg and no markers
 bytes.assign(saved.begin()+1,saved.begin()+1+54);cursor=0;Load(&api,2,54);assert(Count()==1&&Read(0,restored)&&restored.legs==1&&restored.markers[0]==0&&restored.trip==9&&restored.physicalTrip==9);
 cursor=0;Load(&api,1,50);assert(Count()==1&&Read(0,restored)&&restored.trip==0);
 for(unsigned size:{0u,49u,51u}){cursor=0;Load(&api,1,size);assert(!Count());}
 cursor=0;Load(&api,2,50);assert(!Count());cursor=0;Load(&api,4,54);assert(!Count());
 bytes=saved;cursor=0;Load(&api,3,bytes.size()-1);assert(!Count());
 bytes=saved;bytes[0]=kMaxEntries+1;cursor=0;Load(&api,3,bytes.size());assert(!Count());
 bytes=saved;bytes[1+40]=99;cursor=0;Load(&api,3,bytes.size());assert(!Count());
 bytes=saved;bytes[1+45]=2;cursor=0;Load(&api,3,bytes.size());assert(!Count());
 bytes=saved;cursor=0;remap=false;Load(&api,3,bytes.size());assert(!Count());remap=true;
 cursor=0;onResolve=[](){Clear();};Load(&api,3,bytes.size());assert(!Count());
 cursor=0;onRead=[](){Clear();};Load(&api,3,bytes.size());assert(!Count());
 e.progress=NAN;assert(!Valid(e));e.progress=0;e.legs=17;assert(!Valid(e));e.legs=1;e.vehicle=e.rider;assert(!Valid(e));
 Clear();assert(Put(2,second));Erase(2);assert(!Count());
 Clock c;assert(c.Step(.1f,10,30)>.09);assert(c.Step(.1f,10,30)>.09);
 assert(std::fabs(c.Step(.1f,10+3600.0/86400,30)-120)<1e-6);
 assert(c.Step(.1f,10+3600.0/86400,30)<.11);
 assert(c.Step(.1f,9,30)<.11);assert(c.Step(.1f,9,0)==0);
 Clock changed;changed.Step(0,10,30);assert(std::fabs(changed.Step(0,11,60)-1440)<1e-6);
 puts("journey ledger and clock contracts passed");
}
"""
with TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp) / "test.cpp", Path(tmp) / "test"
    cpp.write_text(fixture + source + checks)
    for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-multichar",
                        *flags, "-I", str(root), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
