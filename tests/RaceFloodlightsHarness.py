"""Night races are floodlit: lamps tile the lap, a lamp only changes place while it is out, the spray rides the car."""
from pathlib import Path
import re
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
def flat(path):return re.sub(r'\s+','',(ROOT/path).read_text())
source=r'''
#include "drivables/RaceFloodlightPolicy.h"
#include <cassert>
#include <cmath>
using namespace Drivables::RaceFloodlightPolicy;
int main(){
 Tuning t;
 assert(t.lamps&&t.lamps<=kMaxLamps&&t.height>0&&t.radius>t.spacing);
 //the gap tiles the lap, so a lamp hangs over the same spot every time round
 const float length=30500;
 Layout a=Lay(t,length,0);
 float laps=length/a.gap;
 assert(std::fabs(laps-std::round(laps))<1e-3f&&std::fabs(a.gap-t.spacing)<t.spacing*.5f);
 //nothing to lay without a course, a gap or a lamp
 assert(!Lay(t,0,0).lamps);
 Tuning none=t;none.lamps=0;assert(!Lay(none,length,0).lamps);
 Tuning many=t;many.lamps=99;assert(Lay(many,length,0).lamps==kMaxLamps);
 float last[kMaxLamps];bool seen=false;
 for(float along=-2*length;along<3*length;along+=37){
  Layout l=Lay(t,length,along);
  assert(l.lamps==t.lamps);
  float lit=0;
  for(unsigned i=0;i<l.lamps;++i){
   Slot s=SlotFor(l,i);
   assert(s.level>=0&&s.level<=1);
   //every lamp sits in the window round the player, on a multiple of the gap
   assert(s.distance>along-kBehind*l.gap-1&&s.distance<along+(l.lamps-kBehind)*l.gap+1);
   float steps=s.distance/l.gap;assert(std::fabs(steps-std::round(steps))<1e-2f);
   for(unsigned j=0;j<i;++j)assert(std::fabs(SlotFor(l,j).distance-s.distance)>l.gap*.5f);
   //a lamp that moved was out, or all but, on both sides of the move
   if(seen&&std::fabs(s.distance-last[i])>1)assert(s.level<.02f);
   last[i]=s.distance;lit+=s.level;
  }
  //the road under the player and the stretch ahead are at full strength
  for(unsigned i=0;i<l.lamps;++i){
   Slot s=SlotFor(l,i);
   if(s.distance>along-.5f*l.gap&&s.distance<along+(l.lamps-2.5f)*l.gap)assert(s.level==1.0f);
  }
  assert(lit>l.lamps-1.01f);
  seen=true;
 }
 //the lamps come up and go down over their warm time, inside 0 to 1
 float warm=0;for(unsigned i=0;i<4;++i)warm=Warm(warm,true,.25f);assert(warm==1.0f&&Warm(1,true,1)==1&&Warm(0,false,1)==0);
 assert(Warm(1,false,.25f)==.75f);
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='race-floodlights-') as tmp:
 cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test';cpp.write_text(source)
 subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I'+str(ROOT),str(cpp),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
lights=flat('drivables/RaceFloodlights.cpp')
#lit only on a loaded course under a dark sky, placed over the course itself
assert 'Racing::LoadedCourse()' in lights and '&&AutomaticHeadlightsWanted(pc);' in lights
assert 'RaceCore::At(*track,slot.distance).p;' in lights and 'p.z+s_tuning.height' in lights
assert 'lamp->fadeValue=s_tuning.strength*slot.level*s_warm;' in lights
#the ini's defaults are the header's
ini=(ROOT/'mod/config/DrivablesWeather.ini').read_text()
header=(ROOT/'drivables/RaceFloodlightPolicy.h').read_text()
for key,name in [('fFloodlightSpacing','spacing'),('fFloodlightHeight','height'),('fFloodlightRadius','radius'),('fFloodlightStrength','strength'),('iFloodlights','lamps')]:
 shipped=float(re.search(rf'^{key}=([0-9.]+)$',ini,re.M).group(1))
 built=float(re.search(rf'\b{name} = ([0-9.]+)',header).group(1))
 assert shipped==built,(key,shipped,built)
 assert f'"{key}"' in (ROOT/'drivables/RaceFloodlights.cpp').read_text()
core=flat('Drivables.cpp')
assert core.count('RaceFloodlights::LoadTuning();')==2 and 'RaceFloodlights::Update(dt);' in core and 'RaceFloodlights::Reset();' in core
#the spray is a stream that follows the body, its model carries no ring to leave on the road
spray=flat('drivables/WheelSpray.cpp')
assert 'TempParticle::Spawn(vehicle->parentCell,kSpray,rotation,at,kLifetime,scale,body);' in spray
assert 'NiAVObject*body=(NiAVObject*)GetVehicleNode(vehicle);' in spray and 'if(!pc||!body)return;' in spray
particle=flat('drivables/TempParticle.cpp')
assert 'rotation,point,scale,kReuseOrClone,follow);' in particle
join=float(re.search(r'kJoinSeconds = ([0-9.]+)f',(ROOT/'drivables/WheelSpray.cpp').read_text()).group(1))
life=float(re.search(r'kLifetime = ([0-9.]+)f',(ROOT/'drivables/WheelSpray.cpp').read_text()).group(1))
tool=(ROOT/'tools/build_wheel_spray.py').read_text()
assert float(re.search(r'^EMIT=([0-9.]+)$',tool,re.M).group(1))==join and float(re.search(r'^LIFETIME=([0-9.]+)$',tool,re.M).group(1))==life
subprocess.run([__import__('sys').executable,str(ROOT/'tools/build_wheel_spray.py'),'--check'],check=True,cwd=ROOT/'tools')
print('PASS floodlights tile the lap and fade through their moves, spray follows the body and is built to its join')
