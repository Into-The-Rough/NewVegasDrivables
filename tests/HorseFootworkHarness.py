"""Exercise held input, animation readiness, fixed heading and native velocity intent."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
ROOT = Path(__file__).resolve().parents[1]
source = r'''
#include "drivables/HorseFootwork.h"
#include <cassert>
#include <limits>
using namespace Drivables::HorseFootwork;
int main(){
 for(float hz:{30.f,60.f,144.f}){
  State s;Input in{14,1,false,true,false,0,0,91.875f,.73f,1/hz};Step(s,in);
  in.held=true;in.side=.3f;Step(s,in);assert(Stepping(s)&&s.side==0);
  for(unsigned i=0;i<unsigned(hz/2);++i)Step(s,in);
  assert(Stepping(s)&&s.side==0);
  in.ready=true;float previous=0;
  for(unsigned i=0;i<unsigned(hz);++i){Step(s,in);assert(s.side>=previous&&s.side-previous<=kSideAcceleration/hz+.00001f);previous=s.side;}
  assert(s.side==1);
  float x=0,y=0;Velocity(s,x,y);
  assert(std::fabs(std::hypot(x,y)-kSideSpeed)<.001f);
  assert(std::fabs(x*std::sin(s.heading)+y*std::cos(s.heading))<.001f);
  in.heading=2.1f;Step(s,in);assert(s.heading==.73f);
  in.side=-1;previous=s.side;
  for(unsigned i=0;i<unsigned(hz);++i){Step(s,in);assert(std::fabs(s.side-previous)<=kSideAcceleration/hz+.00001f);previous=s.side;}
  assert(s.side==-1);in.side=0;
  for(unsigned i=0;i<unsigned(hz);++i)Step(s,in);
  assert(Stepping(s)&&s.side==0);
  in.held=false;Step(s,in);assert(!Owns(s));
  in.held=true;in.speed=90;Step(s,in);assert(s.mode==Mode::Braking);
  in.speed=0;Step(s,in);assert(Stepping(s));
  in.safe=false;Step(s,in);assert(!Owns(s));in.safe=true;Step(s,in);assert(!Owns(s));
  in.held=false;Step(s,in);in.held=true;Step(s,in);assert(Stepping(s));
  in.ready=false;for(unsigned i=0;i<unsigned(hz*2);++i)Step(s,in);assert(!Owns(s));
  in.ready=true;Step(s,in);assert(!Owns(s));
  in.held=false;Step(s,in);in.held=true;in.speed=300;Step(s,in);assert(!Owns(s));
  in.speed=0;Step(s,in);assert(!Owns(s));
  ++in.generation;Step(s,in);assert(!Owns(s));
  in.held=false;Step(s,in);in.held=true;Step(s,in);assert(Stepping(s));
  in.dt=std::numeric_limits<float>::quiet_NaN();Step(s,in);assert(!Owns(s));
 }
}
'''
with TemporaryDirectory() as tmp:
 p=Path(tmp);(p/'test.cpp').write_text('#include <initializer_list>\n'+source)
 subprocess.run(['g++','-std=c++17','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I'+str(ROOT),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
print('horse footwork PASS: 30/60/144Hz, pose readiness, direction caps, cancellation, remount and native lateral intent')
