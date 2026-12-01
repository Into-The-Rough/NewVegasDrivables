"""Replay wall response math and side-effect order with native boundary doubles."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import subprocess
import re
root=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--native',action='store_true');args=p.parse_args()
old=subprocess.check_output(['git','show','5f7ebb83:Drivables.cpp'],cwd=root,text=True)
a=old.index('\t\t\ts_snagRampNear = wall.stacked');b=old.index('\t\t\tif (tyreContact && !s_fWallNear',a);old=old[a:b]
bind={'s_snagRampNear':'state.snagRampNear','s_fWallNear':'state.fWallNear','s_wallContact':'state.wallContact','s_dbgWall':'diagnostics.hits','s_dbgRampReject':'diagnostics.rampRejects','s_fvWX':'motion.worldX','s_fvWY':'motion.worldY','s_fSpeedAlpha':'motion.yawSpeed','sinA':'frame.sinHeading','cosA':'frame.cosHeading','dir':'frame.direction','dt':'frame.dt','ExposedEngineFx::Impact':'services.engineImpact','QueueVehicleDetonation':'services.queueDetonation','PulseImpactBlur':'services.impactBlur'}
for f in ['wall','wallColumns','dLow','dHigh','reach','highReach','depthTolerance','halfWidth','lx','ly','colOwnerRef','colMaterial','colX','colY','ox','oy','oz','bx','by']:bind[f]='probe.'+f
old=old.replace('DrivingDynamics::YawInertia(DynamicsParameters())','services.yawInertia()')
for a,b in sorted(bind.items(),key=lambda x:-len(x[0])):old=re.sub(r'(?<![\w.])'+re.escape(a)+r'\b',b,old)
old=old.replace('services.impactBlur(', 'services.impactBlur(veh, ')
prod='\n'.join(l for l in (root/'drivables/WallResponse.cpp').read_text().splitlines() if not l.startswith('#include'))
core=(root/'Drivables.cpp').read_text()
start=core.index('\t\t\tif (!wall.continuation) return false;')
end=core.index('\n\t\t\tif (tyreContact',start)
caller=core[start:end].replace('s_cur->chassisPresentation.fCarPitch','s_fCarPitch')
prefix=r'''
#include <algorithm>
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include <xmmintrin.h>
#include <type_traits>
#include "internal/base_defs.h"
#endif
#include <cmath>
#include <cassert>
#include <cstdio>
#include <vector>
struct NiVector3{float x,y,z;NiVector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){}};
struct TESObjectREFR{unsigned long refID=17;NiVector3 position;};
#include "drivables/WallResponse.h"
#include "drivables/VehicleDamageFx.h"
using namespace Drivables;using namespace WallResponse;
static std::vector<double> trace;static float s_fCarPitch;static int s_fStuckFrames;
static float* observedX;static float* observedY;
static bool cancelBlur=false;static unsigned logs=0,tails=0;
void Log(const char*,...){++logs;}
void ResetDynamicsTyreMemory(){trace.push_back(9);}
namespace Drivables{
 void QueueCollisionDamage(float speed,bool tumble=false,float energy=0){assert(!tumble&&energy==0);trace.insert(trace.end(),{1,speed});}
 void TriggerCameraShake(float a,float b,float c,float d){trace.insert(trace.end(),{6,a,b,c,d});}
}
namespace VehicleImpact{void SubmitContact(const Contact& c){trace.insert(trace.end(),{2,double(c.refID),double(c.rawMaterial),c.inwardSpeed,c.energyKJ,c.distance,c.x,c.y,c.z});}}
float Inertia(){trace.push_back(3);return 2500;}
void Engine(TESObjectREFR* veh,const NiVector3& p,float strength){assert(veh->refID==17);trace.insert(trace.end(),{4,p.x,p.y,p.z,strength,*observedX,*observedY});}
void Detonate(UInt32 id){trace.insert(trace.end(),{5,double(id)});}
bool Blur(TESObjectREFR* veh,float value){
 assert(veh->refID==17);trace.insert(trace.end(),{7,value});
 if(cancelBlur){*observedX=91;*observedY=92;s_fCarPitch=93;s_fStuckFrames=94;return false;}
 return true;
}
void Before(State& state,TESObjectREFR* veh,const Config& c,const BumperProbe::Sweep& probe,
 Motion motion,Frame frame,Diagnostics diagnostics,Services services){
'''
# Production redeclarations omit fixture defaults.
prod=prod.replace('float speed, bool tumble = false, float energyKJ = 0','float speed, bool tumble, float energyKJ')
test=r'''
int main(){
 State a[3]{},b[3]{};Config c;c.mass=1200;c.crashDetonateSpeed=12;
 TESObjectREFR veh;UInt32 ha=0,hb=0,ra=0,rb=0;
 Services effects{Inertia,Engine,Detonate,Blur};
 for(unsigned i=0;i<6000;++i){
  unsigned n=i%3;if(i%131==0){a[n]={};b[n]={};}
  BumperProbe::Sweep p;p.wallColumns=i%2?3:5;p.reach=108;p.highReach=140;p.depthTolerance=25;p.halfWidth=70;
  p.lx=-1;p.ly=0;p.bx=0;p.by=1;p.ox=0;p.oy=100;p.oz=30;p.wall.stacked=i%7==0;
  for(int w=0;w<p.wallColumns;++w){p.dLow[w]=float((i+w*11)%140);p.dHigh[w]=i%19? p.dLow[w]:4096;p.colOwnerRef[w]=i%11?42:0;p.colMaterial[w]=i%11?5:-1;p.colX[w]=float(w*25-50);p.colY[w]=p.dLow[w]+100;}
  a[n].fWallNear=b[n].fWallNear=i%13<9;c.wallSpeedRetain=float(i%5)*.2f;
  float ax=float(int(i%41)-20),ay=float(i%31),az=.5f,bx=ax,by=ay,bz=az;
  Frame f{0,1,i%7?1.0f:-1.0f,.02f};
  trace.clear();s_fCarPitch=3;s_fStuckFrames=4;observedX=&ax;observedY=&ay;
  Before(a[n],&veh,c,p,{ax,ay,az},f,{ha,ra},effects);auto expected=trace;float pitch=s_fCarPitch;int stuck=s_fStuckFrames;
  trace.clear();s_fCarPitch=3;s_fStuckFrames=4;observedX=&bx;observedY=&by;
  auto result=Resolve(b[n],&veh,c,p,{bx,by,bz},f,{hb,rb},effects);assert(result.continuation);
  if(result.impact){s_fCarPitch=0;s_fStuckFrames=0;ResetDynamicsTyreMemory();}
  assert(trace==expected&&ax==bx&&ay==by&&az==bz&&ha==hb&&ra==rb);
  assert(s_fCarPitch==pitch&&s_fStuckFrames==stuck);
  assert(a[n].wallContact.active==b[n].wallContact.active&&a[n].wallContact.clearTime==b[n].wallContact.clearTime&&a[n].snagRampNear==b[n].snagRampNear);
 }
 {
  State physical{},presentation{};physical.fWallNear=presentation.fWallNear=true;
  BumperProbe::Sweep p;p.wallColumns=3;p.reach=p.highReach=108;p.depthTolerance=25;p.halfWidth=70;
  p.lx=-1;p.ly=0;p.bx=0;p.by=1;p.oz=30;
  for(int w=0;w<3;++w){p.dLow[w]=p.dHigh[w]=40;p.colOwnerRef[w]=42;p.colMaterial[w]=5;p.colY[w]=40;}
  float ax=0,ay=20,az=.2f,bx=ax,by=ay,bz=az;
  Frame f{0,1,1,.02f};trace.clear();observedX=&ax;observedY=&ay;
  auto first=Resolve(physical,&veh,c,p,{ax,ay,az},f,{ha,ra},effects);assert(first.impact&&first.continuation);auto expected=trace;
  f.physicalResponse=false;trace.clear();observedX=&bx;observedY=&by;
  auto next=Resolve(presentation,&veh,c,p,{bx,by,bz},f,{hb,rb},effects);assert(next.impact&&next.continuation);
  assert(trace==expected&&!trace.empty());assert(bx==0&&by==20&&bz==.2f);
  assert(Resolve(presentation,&veh,c,p,{bx,by,bz},f,{hb,rb},effects).continuation);
  assert(bx==0&&by==20&&bz==.2f);
 }
 for(bool ground:{false,true}){
  //a coherent column whose bumper-height face is drivable ground never becomes the wall contact
  State s{};s.fWallNear=true;
  BumperProbe::Sweep p;p.wallColumns=3;p.reach=108;p.highReach=140;p.depthTolerance=25;p.halfWidth=70;
  p.lx=-1;p.ly=0;p.bx=0;p.by=1;p.oz=30;
  float d[3]={70,30,60};
  for(int w=0;w<3;++w){p.dLow[w]=p.dHigh[w]=d[w];p.colOwnerRef[w]=42+w;p.colMaterial[w]=5;p.colY[w]=d[w];}
  p.highSupport[1]=ground;
  float x=0,y=20,z=.2f;Frame f{0,1,1,.02f};trace.clear();observedX=&x;observedY=&y;
  auto result=Resolve(s,&veh,c,p,{x,y,z},f,{ha,ra},effects);assert(result.impact&&result.continuation);
  size_t k=0;while(k+5<trace.size()&&!(trace[k]==2&&trace[k+1]>=42&&trace[k+1]<=44))++k;
  assert(k+5<trace.size()&&trace[k+1]==(ground?44:43)&&trace[k+5]==(ground?60:30));
 }
 for(bool physical:{false,true}){
  State state{};state.fWallNear=true;
  BumperProbe::Sweep p;p.wallColumns=3;p.reach=p.highReach=108;p.depthTolerance=25;p.halfWidth=70;
  p.lx=-1;p.ly=0;p.bx=0;p.by=1;p.oz=30;
  for(int w=0;w<3;++w){p.dLow[w]=p.dHigh[w]=40;p.colOwnerRef[w]=42;p.colMaterial[w]=5;p.colY[w]=40;}
  float x=0,y=20,z=.2f;Frame f{0,1,1,.02f,physical};observedX=&x;observedY=&y;
  trace.clear();cancelBlur=true;logs=tails=0;s_fCarPitch=3;s_fStuckFrames=4;
  assert(!Caller(state,&veh,c,p,{x,y,z},f,{ha,ra},effects));
  assert(x==91&&y==92&&s_fCarPitch==93&&s_fStuckFrames==94);
  assert(!logs&&!tails&&trace.size()>=2&&trace[trace.size()-2]==7);
  cancelBlur=false;
 }
 puts("wall response: 6000 frames, impact/constrained contact, fallback arms, momentum/yaw and exact effect order PASS");
 puts("wall response: drivable ground columns excluded from the wall contact PASS");
 puts("wall response: callback cancellation stops logging, actual caller writes and subsequent tail in both physical modes PASS");
}
'''
bridge='''
bool Caller(State& state,TESObjectREFR* veh,const Config& c,const BumperProbe::Sweep& probe,
 Motion motion,Frame frame,Diagnostics diagnostics,Services services){
 auto wall=Resolve(state,veh,c,probe,motion,frame,diagnostics,services);
'''+caller+'\n ++tails;return true;\n}\n'
work=root/'build/core_to_10000/impact_lifetime_20261020/wall'/('native'if args.native else 'host')
work.mkdir(parents=True,exist_ok=True)
code=prefix+old+'}\n'+prod+bridge+test
(work/'wall.cpp').write_text(code)
with TemporaryDirectory(prefix='run-',dir=work if args.native else None) as folder:
 directory=Path(folder);cpp=directory/'wall.cpp';cpp.write_text(code)
 def win(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
 modes=[('win32',['/O2','/fp:precise']),('rtc',['/Od','/RTC1','/fp:precise'])] if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]
 for mode,flags in modes:
  exe=directory/(mode+('.exe'if args.native else ''))
  if args.native:
   command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+win(root),win(cpp),'/Fe:'+win(exe)])
   bat=directory/(mode+'.bat');bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n')
   subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=directory,check=True)
  else:subprocess.run(['g++','-std=c++17',*flags,'-I',str(root),str(cpp),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
