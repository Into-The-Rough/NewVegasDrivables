"""Run the production grid layout and owned-car setup, without launching FNV."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
root=Path(__file__).resolve().parents[1]
source=(root/'drivables/Racing.cpp').read_text()
a=source.index('unsigned slot = (i + s_entrants - 1)');b=source.index('if (const Config* c = ProfileForForm(r.base))',a)
layout=source[a:b]
a=source.index('if (!i && own) {',b);opening=source.index('{',a);depth=1
for end in range(opening+1,len(source)):
    depth+=(source[end]=='{')-(source[end]=='}')
    if not depth:break
owned=source[opening+1:end]
assert 'if (own && !stageOwn) {' in source
prefix=r'''
#include "dynamics/RaceCore.h"
#include "drivables/RepconnArenaRace.h"
#include <cassert>
#include <cstdio>
using namespace RaceCore;
using namespace Drivables;
using UInt32=unsigned;
Track s_track;unsigned s_entrants=8;enum {Cars,Bicycles,Horses};
struct Racer {Car car;Progress progress;unsigned vehicle=0,base=0;bool positioned=false,mounted=false,boarded=false;};
struct Base {unsigned refID=77;} base;
struct RefObject {Base* baseForm=&base;} ref;
RefObject* Ref(unsigned){return &ref;}
unsigned reads=0;
void ReadCar(Racer& r){++reads;r.car.p={999,999,999};}
Racer Slot(unsigned i,bool own,Point anchor,bool kartCourse,bool buggyCourse){
 bool stageOwn=own;unsigned grid=Cars;Racer r;
'''+layout+r'''return r;}
void Own(Racer& r,bool stageOwn){unsigned own=7;
'''+owned+r'''}
int main(){
 s_track.count=256;s_track.length=50000;s_track.halfWidth=1000;
 for(unsigned i=0;i<s_track.count;++i){float t=i*2*kPi/s_track.count;s_track.points[i]={8000*std::sin(t),8000*std::cos(t),300};}
 for(unsigned course=0;course<3;++course)for(Point anchor: {Point{123,456,300},Point{-6000,5000,500}}){
  Racer slots[8];
  for(unsigned i=0;i<8;++i){
   auto loan=Slot(i,false,anchor,course==0,course==1);auto own=Slot(i,true,anchor,course==0,course==1);
   assert(Distance(loan.car.p,own.car.p)<.001f&&loan.car.heading==own.car.heading);
   assert(own.progress.distance==own.car.distance&&own.car.distance<0);
   slots[i]=own;
   for(unsigned j=0;j<i;++j)assert(Distance(slots[i].car.p,slots[j].car.p)>299);
  }
  auto expected=slots[0];Own(slots[0],true);
  assert(slots[0].vehicle==7&&slots[0].mounted&&slots[0].boarded&&!slots[0].positioned&&!reads);
  assert(Distance(slots[0].car.p,expected.car.p)<.001f&&slots[0].progress.distance==expected.progress.distance);
 }
 puts("PASS production grid: owned and loan cars share assigned slots, independent of pit position; live car remains pending placement");
}
'''
with TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'grid.cpp';exe=Path(tmp)/'grid';cpp.write_text(prefix)
    subprocess.run(['g++','-std=c++17','-g','-fsanitize=address,undefined','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
