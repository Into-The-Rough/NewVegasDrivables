#!/usr/bin/env python3
"""Exercise the extracted DRVD codec and map lifecycle with a byte-backed serializer."""
from pathlib import Path
import re
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
source=(ROOT/'drivables/DoorDamageRuntime.cpp').read_text()
baseline=subprocess.check_output(['git','show','1498a89d:Drivables.cpp'],cwd=ROOT,text=True)

def block(text,name):
 m=re.search(r'^\t(?:static )?[^\n]+\b'+name+r'\([^;]*?\n\t\{',text,re.M);assert m,name
 a=text.index('{',m.start());i=a+1;d=1
 while d:d+=(text[i]=='{')-(text[i]=='}');i+=1
 return text[m.start():i]

def normalize(text):
 #glass additions are covered by InterceptorDoorGlassHarness; preserve prior physics call order
 text=re.sub(r'\t\tif \(root && prop.shatteredGlass\) \{.*?\n\t\t\}\n','',text,flags=re.S)
 text=re.sub(r'^.*s_detachedDoorProps\[.*\]\.shatteredGlass = nullptr;\n','',text,flags=re.M)
 text=text.replace('static ','').replace('DoorDamageEnabled()','s_cfgGlobal.doorDamage')
 text=text.replace('DoorDamagePlayerDriving(veh->refID)','s_playerSession.driving && s_playerSession.vehRefID == veh->refID')
 text=text.replace('PlayVehicleSound(config->sndDoorTear, 1.0f);','PlayVehicleSound(config->sndDoorTear);')
 text=text.replace('DoorLaunchVelocity(veh->refID, inheritedX, inheritedY);','if (VehicleSessionState* bank = SessionForVehicle(veh->refID)) { inheritedX = bank->fvWX * 70.0f; inheritedY = bank->fvWY * 70.0f; }')
 return re.sub(r'\s+','',text)
for name in ['DoorProfileID','MissingDoorMask','InitializeDetachedDoorProp','LogDetachedDoorInitFailure','TrackDetachedDoorProp']:
 assert normalize(block(source,name))==normalize(block(baseline,name)),name
print('5 door runtime bodies preserve baseline order outside the tested glass additions')
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <limits>
#include <map>
#include <vector>
#include "drivables/DoorDamage.h"
using UInt32=std::uint32_t;using UInt8=std::uint8_t;
using namespace Drivables;
constexpr UInt32 kDoorDamageRecordVersion=2,kDoorDamageRecordEntrySize=21;
struct NVSESerializationInterface {
 std::vector<UInt8> bytes;std::size_t pos=0;bool opening=true;unsigned resolutions=0;
 bool OpenRecord(UInt32 kind,UInt32 version){assert(kind=='DRVD'&&version==2);return opening;}
 void WriteRecordData(const void* p,unsigned n){auto b=(const UInt8*)p;bytes.insert(bytes.end(),b,b+n);}
 void WriteRecord32(UInt32 v){WriteRecordData(&v,4);}void WriteRecord8(UInt8 v){bytes.push_back(v);}
 void ReadRecordData(void* p,unsigned n){assert(pos+n<=bytes.size());memcpy(p,bytes.data()+pos,n);pos+=n;}
 UInt32 ReadRecord32(){UInt32 v;ReadRecordData(&v,4);return v;}UInt8 ReadRecord8(){UInt8 v;ReadRecordData(&v,1);return v;}
 bool ResolveRefID(UInt32 id,UInt32* out){resolutions++;*out=id+100;return id!=7;}
};
namespace OneBody {UInt32 MigratedHullFor(UInt32 id){return id==101?900:0;}}
std::map<UInt32,DoorDamage::State> s_doorDamageMap;
std::vector<UInt32> seen;
void NoteSeenVehicle(UInt32 id){seen.push_back(id);}void Log(const char*,...){}
bool _finite(float x){return std::isfinite(x);}
'''
functions='\n'.join(block(source,n) for n in ['MissingDoorMask','TransferDoorDamage','ClearDoorDamage','SaveDoorDamage','LoadDoorDamage'])
checks=r'''
int main(){
 s_doorDamageMap[1]={{2,3},1};s_doorDamageMap[2]={{0,0},0};s_doorDamageMap[7]={{5,6},2};
 NVSESerializationInterface ser;SaveDoorDamage(&ser);assert(ser.bytes.size()==4+2*21);
 assert(ser.bytes[0]==2&&ser.bytes[4]==1&&ser.bytes[8]==1);
 s_doorDamageMap.clear();LoadDoorDamage(&ser,2,ser.bytes.size());
 assert(ser.pos==ser.bytes.size()&&ser.resolutions==2&&s_doorDamageMap.size()==1);
 assert(MissingDoorMask(900)==1&&s_doorDamageMap[900].damage[1]==3&&seen==std::vector<UInt32>{900});
 TransferDoorDamage(900,901);assert(!MissingDoorMask(900)&&MissingDoorMask(901)==1);
 TransferDoorDamage(999,901);assert(s_doorDamageMap.size()==1);
 UInt32 refs[16]={};assert(ClearDoorDamage(refs,16)==1&&refs[0]==901&&s_doorDamageMap.empty());
 for(UInt32 i=0;i<20;i++)s_doorDamageMap[i]={{1,0},0};
 assert(ClearDoorDamage(refs,16)==16&&s_doorDamageMap.empty()&&refs[15]==15);
 ser.pos=0;LoadDoorDamage(&ser,3,ser.bytes.size());assert(!ser.pos);
 LoadDoorDamage(&ser,1,3);assert(!ser.pos);
 ser.bytes[0]=3;LoadDoorDamage(&ser,2,ser.bytes.size());assert(ser.pos==4&&s_doorDamageMap.empty());
 NVSESerializationInterface invalid;invalid.WriteRecord32(1);invalid.WriteRecord32(4);invalid.WriteRecord8(255);
 float damage[2]={std::numeric_limits<float>::quiet_NaN(),-3};invalid.WriteRecordData(damage,8);
 LoadDoorDamage(&invalid,1,17);assert(s_doorDamageMap[104].missingMask==3&&s_doorDamageMap[104].damage[0]==0&&s_doorDamageMap[104].damage[1]==0);
 assert(ClearDoorDamage(nullptr,0)==0&&s_doorDamageMap.empty());
 NVSESerializationInterface closed;closed.opening=false;SaveDoorDamage(&closed);assert(closed.bytes.empty());
 NVSESerializationInterface old;old.WriteRecord32(1);old.WriteRecord32(5);old.WriteRecord8(3);
 float previous[2]={12,45};old.WriteRecordData(previous,8);LoadDoorDamage(&old,1,17);
 assert(s_doorDamageMap[105].damage[0]==12&&s_doorDamageMap[105].damage[1]==45&&s_doorDamageMap[105].damage[2]==0&&s_doorDamageMap[105].missingMask==3);
 s_doorDamageMap.clear();s_doorDamageMap[8]={{1,2,30,45},12};
 NVSESerializationInterface rear;SaveDoorDamage(&rear);assert(rear.bytes.size()==25);
 s_doorDamageMap.clear();LoadDoorDamage(&rear,2,rear.bytes.size());assert(s_doorDamageMap[108].missingMask==12&&s_doorDamageMap[108].damage[2]==30&&s_doorDamageMap[108].damage[3]==45);
 puts("door damage DRVD v1 migration and v2 four-door bytes, malformed input, remap, transfer and reset contracts passed");
}
'''
with tempfile.TemporaryDirectory() as tmp:
 cpp=Path(tmp)/'test.cpp';cpp.write_text(fixture+functions+checks)
 for flags in [['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']]:
  exe=Path(tmp)/'test';subprocess.run(['g++','-std=c++17','-Wno-multichar','-I',str(ROOT),*flags,str(cpp),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
