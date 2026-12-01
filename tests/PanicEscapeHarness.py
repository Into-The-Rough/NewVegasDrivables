"""Exercise panic pace and reduced obstacle caution without changing physical limits."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
code = r'''
#include "drivables/UnderFire.h"
#include "dynamics/RoadSectionFollow.h"
#include <cassert>
#include <cstdio>
using namespace RoadSectionFollow;
Command Road(bool hurried, float room, bool supported=true, bool held=false) {
 Route route;
 for(unsigned i=0;i<50;++i)route.nodes.push_back({{0,float(i*200),0},150,80,6,false});
 assert(!Prepare(route));
 State state;state.progress=state.progressAnchor=2000;
 Input input;input.pose.point={0,2000,0};input.cruise=12;input.dt=.1f;input.hurried=hurried;input.held=held;
 Command command;
 for(unsigned i=0;i<80;++i){
  Frame frame=Plan(route,state,input);assert(frame.valid);
  Probes probes;for(auto& lane:probes.lanes)lane={true,supported,std::fmin(room,frame.range),frame.range};
  command=Step(state,frame,input,probes);
 }
 return command;
}
WanderSteer::Command Wander(bool hurried,float room,bool cliff=false) {
 WanderSteer::State state;WanderSteer::Inputs input;
 input.dt=.1f;input.cruise=12;input.feelerRange=2000;input.brakeDecel=5;input.hurried=hurried;
 input.groundLeft=input.groundCentre=input.groundRight={true,1,true,cliff?-500.f:0};
 input.nearLeft=input.nearCentre=input.nearRight=input.groundCentre;
 input.feelerLeft=input.feelerCentre=input.feelerRight={true,room/2000,true,0};
 return WanderSteer::Step(state,input);
}
int main(){
 assert(Road(true,10000).pace>Road(false,10000).pace);
 assert(Road(true,10000).pace<=12);
 assert(Road(true,250).pace>Road(false,250).pace);
 assert(Road(true,70).pace>0&&Road(false,70).brake==1);
 assert(Wander(true,250).pace>Wander(false,250).pace);
 for(bool hurried:{false,true}){
  assert(Road(hurried,20).brake==1&&!Road(hurried,20).throttle);
  assert(Road(hurried,10000,false).brake==1);
  assert(Road(hurried,10000,true,true).brake==1);
  assert(Wander(hurried,20).brake==1);
  assert(Wander(hurried,2000,true).brake==1&&!Wander(hurried,2000,true).throttle);
 }
 assert(Drivables::UnderFire::Pace(12,18,0,false)<=18);
 assert(Drivables::UnderFire::Pace(4,8,10,true)<=8);
 puts("panic escape: faster road pace, later road/wander braking, normal top speed, wall/unsupported/hold/cliff stops passed");
}
'''

with TemporaryDirectory() as folder:
    source = Path(folder) / 'panic.cpp'
    binary = Path(folder) / 'panic'
    source.write_text(code)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(source), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
