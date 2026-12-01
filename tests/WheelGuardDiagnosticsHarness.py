"""Replay production wheel-clearance reporting with deterministic clock/query boundaries."""
from pathlib import Path
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
old=subprocess.check_output(['git','show','7736b448:Drivables.cpp'],cwd=ROOT,text=True)
def block(text,marker):
 start=text.index(marker);end=text.index('{',start)+1;depth=1
 while depth:depth+=(text[end]=='{')-(text[end]=='}');end+=1
 return text[start:end]
def body(text,marker):
 found=block(text,marker);return found[found.index('{')+1:-1]
def strip(text):return '\n'.join(line for line in text.splitlines() if not line.startswith('#include') and line!='#pragma once')
prefix=r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include "drivables/Config.h"
#include "dynamics/HavokBody.h"
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESForm {UInt32 refID=0;};
struct TESObjectREFR {TESForm* baseForm=nullptr;};
struct LARGE_INTEGER {long long QuadPart=0;};
long long ticks=0,frequency=1000000;unsigned calls=0;
void QueryPerformanceCounter(LARGE_INTEGER* out){out->QuadPart=ticks;}
bool QueryPerformanceFrequency(LARGE_INTEGER* out){out->QuadPart=frequency;++calls;return frequency!=0;}
void Log(const char* fmt,...){char line[8192];va_list args;va_start(args,fmt);vsnprintf(line,sizeof(line),fmt,args);va_end(args);puts(line);}
#include "drivables/SceneQueries.h"
namespace Drivables {
namespace SceneQueries {GroundQueryStats counters;const GroundQueryStats& Stats(){return counters;}}
'''
scene=(ROOT/'drivables/SceneApi.h').read_text()
a=scene.index('\tinline constexpr const char* kWheelNames6');b=scene.index('};',a)+2
prefix+=scene[a:b]+'\n}\n'
checks=r'''
namespace Drivables {
bool Landscape(TESObjectREFR* vehicle,float x,float y,float* z){assert(vehicle);Log("terrain %.2f %.2f",x,y);*z=x-y;return x>0;}
void replay(){
 Config config;config.wheelPresentationCap=11;config.wheelTravelUpF=12;config.wheelTravelUpR=13;
 TESForm base;base.refID=42;TESObjectREFR vehicle;vehicle.baseForm=&base;
 for(unsigned step=0;step<1800;++step){
  Inspect::ResetFrame();
  for(int w=0;w<6;++w){
   auto& trace=Inspect::Sample(w);
   trace.valid=(step+w)%7!=0;trace.frame=step;trace.substeps=step%5;
   trace.pre=float(int(step%13)-6)-w;trace.post=float(int(step%17)-8)+w;
   trace.correction=step*.001f;trace.presentation=.25f*w;trace.rawTravel=step*.03f;
   trace.appliedTravel=trace.rawTravel*.7f;trace.groundTravel=2;trace.presentationTravel=1;
   trace.travelCap=14;trace.capSaturated=step%3;trace.residualPasses=step%4;
   trace.preProbe.sample=(step+w)%6-1;trace.postProbe.sample=trace.preProbe.sample;
   trace.preProbe.valid=trace.postProbe.valid=trace.valid;trace.postProbe.derived=true;
   trace.postProbe.ground.rayX=step%2?30:-30;trace.postProbe.ground.rayY=w;
   trace.postProbe.ground.ownerRefID=99;trace.postProbe.ground.shapeKeys[7]=1234;
   trace.node=(UInt8*)(size_t)(0x1000+w);trace.parent=(UInt8*)0x2000;
  }
  GroundQueryStats before;LARGE_INTEGER start;
  Inspect::Begin(1+step/600,42+(step/300)%2,before,start);
  ticks+=step%127==0?-5:17+step%350;
  auto& q=SceneQueries::counters;
  if(step%121==0)q={};
  q.rays+=6;q.hits+=5;q.accepted+=4;q.selfRejected+=2;q.actorRejected+=1;
  q.foreignVehicleRejected+=3;q.aboveAxleRejected+=4;q.invalid+=1;q.budget+=step%2;q.busy+=step%3;
  float dt=step<500?.001f:step<1100?.017f:.04f;
  Inspect::EndFrame(dt,before,start,step%43==0?9:step%47==0?-1:6);
  if(step%31==0)Inspect::Summary(&vehicle,1+step/600,config,.125f,Landscape);
  auto& p=Inspect::s_wheelGuardPerf;
  assert(p.stored<=256&&p.wheelCount>=0&&p.wheelCount<=6&&p.totalMicros>=0);
  Log("state %u %u %u %u %u %u %.9f %.9f %.9f %u",p.refID,p.baseID,p.frames,p.stored,p.dropped,p.wheelCount,p.elapsed,p.totalMicros,p.maxMicros,calls);
 }
 //a failed frequency query is retried; frame reset does not reset the performance window
 Inspect::s_wheelGuardQpcToMicros=0;frequency=0;GroundQueryStats before;LARGE_INTEGER start;
 Inspect::Begin(10,20,before,start);ticks+=100;Inspect::EndFrame(.01f,before,start,0);
 frequency=1000000;Inspect::Begin(10,20,before,start);ticks+=100;Inspect::EndFrame(.01f,before,start,0);
 assert(Inspect::s_wheelGuardPerf.frames==2&&Inspect::s_wheelGuardPerf.totalMicros==100);
 Log("clock retry %u",calls);
}
}
int main(){Drivables::replay();}
'''
oldtypes=old[old.index('\tenum WheelClearanceSample'):old.index('\tstatic void KeepWheelClearance')]+block(old,'\tstruct WheelGuardTrace')+';'
oldcode=old[old.index('\tstatic const char* WheelClearanceSampleName'):old.index('\tstatic bool LandscapeHeightAt')]
a=oldcode.index('\tstruct WheelGuardTrace');b=oldcode.index('\tstatic WheelGuardTrace',a);oldcode=oldcode[:a]+oldcode[b:]
report=body(old,'\t\t\t\tif (measureWheelGuard) {')
summary=body(old,'\t\t\tif (s_cur == &s_playerSession && UsesWheelWidthGuard(c)) {').replace('s_cur->vehRefID','refID').replace('s_cur->wheelClearanceLift','lift').replace('LandscapeHeightAt','landscapeHeight')
oldcode+='''
void ResetFrame(){for(int w=0;w<6;++w)s_dbgWheelGuard[w]=WheelGuardTrace();}
WheelGuardTrace& Sample(int wheel){return s_dbgWheelGuard[wheel];}
void Begin(UInt32 refID,UInt32 baseID,GroundQueryStats& before,LARGE_INTEGER& start){BeginWheelGuardPerf(refID,baseID,before,start);}
void EndFrame(float dt,const GroundQueryStats& wheelGuardQueriesBefore,const LARGE_INTEGER& wheelGuardStart,int wheelCount){
'''+report+'''
}
void Summary(TESObjectREFR* veh,UInt32 refID,const Config& c,float lift,bool(*landscapeHeight)(TESObjectREFR*,float,float,float*)){
'''+summary+'\n}\n'
versions={
 'before':prefix+'namespace Drivables {\n'+oldtypes+oldcode+'\n}\nnamespace Inspect=Drivables;\n'+checks,
 'after':prefix+'#include "drivables/WheelGuardDiagnostics.h"\n'+strip((ROOT/'drivables/WheelGuardDiagnostics.cpp').read_text())+'\nnamespace Inspect=Drivables::WheelGuardDiagnostics;\n'+checks,
}
with tempfile.TemporaryDirectory(prefix='wheel-diagnostics-') as tmp:
 for mode,flags in [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
  results=[]
  for name,code in versions.items():
   cpp=Path(tmp)/(name+'.cpp');cpp.write_text(code);exe=Path(tmp)/name
   subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
   results.append(subprocess.check_output([str(exe)]))
  assert results[0]==results[1],f'{mode}: logs, query order or state differ'
  print(mode+': 1800 wheel frames, bounded samples, report selection, counter resets and clock retry match baseline')
