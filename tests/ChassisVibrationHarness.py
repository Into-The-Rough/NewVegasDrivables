"""Replay sprung display blending and rail sleeper presentation."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import re
root=Path(__file__).resolve().parents[1]
old=subprocess.check_output(['git','show','5f7ebb83:Drivables.cpp'],cwd=root,text=True)
current=(root/'drivables/ChassisPresentation.cpp').read_text()
def function(source,marker):
 a=source.index(marker);b=source.index('{',a);d=1;e=b
 while d:e+=1;d+=(source[e]=='{')-(source[e]=='}')
 return source[a:e+1]
a=old.index('\t\t//sprung heave and roll-centre offsets render only');b=old.index('\t\tfloat sprungVisZ =',a);sprung=old[a:b]
a=old.index('\t\tfloat railTravel[4] =',old.index('static VehicleStepPose ApplyVehicleStepPose'));b=old.index('\t\toutZ += railBody;',a);rail=old[a:b]
for a,b in {'s_sprungVisBlend':'blend','s_dynamics':'dynamics','s_cfg':'config','s_sprungVisZOut':'state.sprungVisZOut','s_sprungSwayOut':'state.sprungSwayOut','s_sprungNodOut':'state.sprungNodOut'}.items():sprung=sprung.replace(a,b)
rail=rail.replace('float railTravel[4] = {};\n\t\tfloat railBody = 0;','RailPose pose;')
for a,b in {'railTravel':'pose.travel','railBody':'pose.body','wy':'frame.forward','railWheel':'frame.onRail','velX':'frame.speed','dt':'frame.dt','railActive':'frame.active','s_airborne':'frame.airborne','s_railDistance':'state.railDistance','s_railBlend':'state.railBlend','s_dbgRailAmp':'peakAmplitude','s_dbgRailFrames':'activeFrames'}.items():rail=re.sub(r'(?<![\w.])'+re.escape(a)+r'\b',b,rail)
prefix=r'''
#include "drivables/ChassisPresentation.h"
#include <cmath>
#include <cassert>
#include <cstdio>
using namespace Drivables;using namespace ChassisPresentation;
float Approach(float c,float t,float r,float dt){float f=r*dt;if(f>1)f=1;return c+(t-c)*f;}
float Remap(float v,float a,float b,float c,float d){float t=(v-a)/(b-a);if(t<0)t=0;else if(t>1)t=1;return c+(d-c)*t;}
'''
code='void BeforeSprung(State& state,float& blend,const Config& config,const DrivingDynamics::State& dynamics,float dt){'+sprung+'}\n'
code+='RailPose BeforeRails(State& state,const Config& c,const RailFrame& frame,float& peakAmplitude,UInt32& activeFrames){'+rail+'return pose;}\n'
code+='namespace Drivables::ChassisPresentation {\n'+function(current,'\tvoid AdvanceSprung(')+function(current,'\tRailPose AdvanceRails(')+'\n}\n'
test=r'''
int main(){
 State a[3]{},b[3]{};float ba=0,bb=0,pa=0,pb=0;UInt32 da=0,db=0;Config c;DrivingDynamics::State d;
 for(unsigned i=0;i<12000;++i){
  unsigned n=i%3;if(i%149==0){a[n]={};b[n]={};}
  if(i%197==0){a[n]=a[(n+1)%3];b[n]=b[(n+1)%3];}
  c.mass=i%7?1200:3000;c.rollCentreDrop=.5f;c.railSleeperSpacing=float(i%100);c.railWheelJiggle=float(i%7);c.railBodyJiggle=.3f;
  d.sprungValid=i%13<9;d.sprungHeave=std::sin(float(i));d.sprungPitch=std::sin(float(i)*.2f);d.sprungRoll=std::cos(float(i));
  float dt=i%101?float(i%4+1)/240:0;
  BeforeSprung(a[n],ba,c,d,dt);AdvanceSprung(b[n],bb,c,d,dt);
  assert(ba==bb&&a[n].sprungVisZOut==b[n].sprungVisZOut&&a[n].sprungSwayOut==b[n].sprungSwayOut&&a[n].sprungNodOut==b[n].sprungNodOut);
  float forward[4]={90,90,-90,-90};bool wheels[4]={i%2==0,i%3==0,i%5==0,i%7==0};
  RailFrame f{forward,wheels,float(int(i%71)-35),dt,i%3==0,i%7==0};
  auto x=BeforeRails(a[n],c,f,pa,da),y=AdvanceRails(b[n],c,f,pb,db);
  assert(x.body==y.body&&pa==pb&&da==db&&a[n].railDistance==b[n].railDistance);
  for(int w=0;w<4;++w)assert(x.travel[w]==y.travel[w]&&a[n].railBlend[w]==b[n].railBlend[w]);
 }
 puts("chassis vibration: 12000 frames, sprung validity/fades, global blend, independent banks and rails PASS");
}
'''
with TemporaryDirectory() as folder:
 cpp=Path(folder)/'vibration.cpp';cpp.write_text(prefix+code+test)
 for flags in [['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']]:
  exe=Path(folder)/'vibration'
  subprocess.run(['g++','-std=c++17',*flags,'-I',str(root),str(cpp),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
