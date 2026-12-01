"""Exercise the production diagnostics and assert the softer plant settings."""
import configparser
import subprocess
import tempfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
source=(ROOT/'drivables/RoadsideDestruction.cpp').read_text()
find=source[source.index('\tstatic const DestructibleSpec* FindDestructible'):source.index('\n\tstatic void SpawnDestructionCloud')]
trace=source[source.index('\tvoid TraceRoadsideProbe'):source.index('\n\tstatic void LogRoadsideVeto')]
probe=(ROOT/'drivables/BumperProbe.cpp').read_text()
start=probe.index('\t\tbool traceProps = false;')
cadence=probe[start:probe.index('\n\t\tfor (int column',start)]
due=source[source.index('\tbool RoadsideProbeDue('):source.rindex('\n}')]
code=r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <strings.h>
#include <string>
#include <vector>
using UInt32=uint32_t;
#define _stricmp strcasecmp
struct DestructibleSpec {const char* editorID;float breakEnergyKJ,impactWorkKJ;};
DestructibleSpec s_destructibles[]={{"NVBananaYucca",.2f,.03f},{"YuccaANV",.3f,.05f}};
UInt32 s_destructibleCount=2,s_deferDisableCount=0;
struct {UInt32 refID=0;} s_deferDisable[8];
float s_propProbeLogTimer=0;
struct TESForm {unsigned refID=8;const char* name="YuccaANV";const char* GetEditorID(){return name;}};
struct TESObjectREFR {unsigned refID=9;TESForm* baseForm;};
namespace RoadsideSafety {constexpr unsigned kMailboxBase=0x17F2E;const char* veto=nullptr;const char* Rejection(TESObjectREFR*,bool=false){return veto;}}
std::vector<std::string> logs;
void Log(const char* fmt,...){char b[2048];va_list args;va_start(args,fmt);vsnprintf(b,sizeof(b),fmt,args);va_end(args);logs.emplace_back(b);}
FIND
TRACE
void Tick(bool ai,float dt){
 TESObjectREFR vehicle{1,nullptr};auto veh=&vehicle;
 struct{bool ai;float dt,forwardSpeed=2,throttle=1;}frame{ai,dt};
 struct{float impactEnergyKJ=2.4f,ox=66000,oy=117000,oz=50,bx=1,by=0,bz=0,halfWidth=73,reach=108,castLen=160;int wallColumns=5;}sweep;
 struct{float mass=1200;}c;
 CADENCE
}
int main(){
 TESForm base;TESObjectREFR owner{9,&base};
 auto check=[&](const char* reason,bool hit,unsigned actor,TESObjectREFR* ref,float distance,float energy){
  TraceRoadsideProbe(1,2,hit,actor,ref,9,distance,108,energy);
  assert(logs.back().find(std::string("col 2 ")+reason+" ref ")!=std::string::npos);
 };
 check("miss",false,0,nullptr,-1,2);
 check("actor",true,3,&owner,20,2);
 check("out-of-reach",true,0,&owner,108,2);
 check("ownerless",true,0,nullptr,20,2);
 owner.baseForm=nullptr;check("no-base",true,0,&owner,20,2);owner.baseForm=&base;
 base.name=nullptr;check("no-editor-id",true,0,&owner,20,2);
 base.name="";check("no-editor-id",true,0,&owner,20,2);
 base.name="SomeModYucca";check("unlisted",true,0,&owner,20,2);
 base.name="YuccaANV";check("below-threshold",true,0,&owner,20,.299f);
 check("eligible",true,0,&owner,20,.3f);
 assert(logs.back().find("need 0.300 work 0.050")!=std::string::npos);
 s_deferDisable[0].refID=9;s_deferDisableCount=1;check("pending",true,0,&owner,20,2);
 RoadsideSafety::veto="protected-scol";check("protected-scol",true,0,&owner,20,2);RoadsideSafety::veto=nullptr;
 base.name="nvbananayucca";s_deferDisableCount=0;check("eligible",true,0,&owner,20,.2f);
 assert(logs.back().find("need 0.200 work 0.030")!=std::string::npos);
 logs.clear();for(int i=0;i<200;++i)Tick(false,.01f);assert(logs.size()==4);
 for(int i=0;i<1000;++i)Tick(true,.01f);assert(logs.size()==4);
 puts("roadside diagnostics PASS: miss/actor/range/owner/ID/threshold/pending gates, exact low-energy precision, 2Hz player-only cadence");
}
'''.replace('FIND',find+'\n'+due).replace('TRACE',trace).replace('CADENCE',cadence)

ini=configparser.ConfigParser(interpolation=None,strict=False);ini.optionxform=str
ini.read(ROOT/'config/NewVegasDrivables.ini')
expected={**{f'TreeJosh{c}NV':(6,2,'wood') for c in 'ABCDE'},
          **{f'Yucca{c}NV':(.3,.05,'vegetation') for c in 'ABC'},
          **{name:(.2,.03,'vegetation') for name in ('NVBananaYucca','NVBananaYuccaPicked',
              'NVBananaYuccaWithered')}}
for key,(threshold,work,kind) in expected.items():
    a,b,c=ini['Destructibles'][key].split(',')
    assert (float(a),float(b),c)==(threshold,work,kind) and 0<float(b)<=float(a)
assert ini['Destructibles']['SignStop01']=='1.5,0.6,thin_metal'
for unsafe in ('BananaYuccaPickable','BananaYuccaPickableWestside','SCOLWoodSignStop01',
               'SCOLWoodSignStop02','NVWoodBarrel','DoorBarricade','JerseyBarricade01'):
    assert unsafe not in ini['Destructibles']
print('plant INI PASS: 11 decorative variants retain thresholds; functional plants, collections and unapproved barriers excluded',flush=True)
with tempfile.TemporaryDirectory(prefix='roadside-prop-') as temp:
    cpp=Path(temp)/'test.cpp';exe=Path(temp)/'test';cpp.write_text(code)
    for flags in (['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']):
        subprocess.run(['g++','-std=c++17',*flags,str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
