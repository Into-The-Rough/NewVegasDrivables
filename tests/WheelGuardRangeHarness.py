"""The wheel guard is drawn detail: a car past its range keeps its suspension pose and asks no rays for it."""
from pathlib import Path
import re
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
source=r"""
#include "drivables/WheelGuardRange.h"
#include <cassert>
#include <cmath>
using namespace Drivables::WheelGuardRange;
int main(){
 float viewer[3]={1000,2000,300};
 float here[3]={1000,2000,300},near[3]={1000+kRange-1,2000,300},far[3]={1000+kRange+1,2000,300};
 float above[3]={1000,2000,300+kRange+1},diagonal[3]={1000+kRange*.6f,2000+kRange*.6f,300+kRange*.6f};
 //the player's own car and anything close by are corrected, in every direction the range is a sphere
 assert(Within(here,viewer)&&Within(near,viewer)&&!Within(far,viewer)&&!Within(above,viewer)&&!Within(diagonal,viewer));
 //with no viewer or a position that is not a number the guard stays on
 float broken[3]={NAN,0,0};
 assert(Within(here,nullptr)&&Within(nullptr,viewer)&&Within(broken,viewer));
 //under a pixel: a unit at the range, seen at 75 degrees on 1440 lines
 float pixels=1440/(2*kRange*std::tan(75*.5f*3.14159265f/180*9/16));
 assert(kRange>=2048&&pixels<1.0f);
 return 0;
}
"""
with tempfile.TemporaryDirectory(prefix='wheel-guard-range-') as tmp:
 cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test';cpp.write_text(source)
 subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I'+str(ROOT),str(cpp),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
flat=re.sub(r'\s+','',(ROOT/'drivables/WheelClearance.cpp').read_text())
#the range is one more reason the guard stands down, beside flight and a rollover, so its release path is the one they use
assert 'boolguardRange=WheelGuardRange::Within(&veh->position.x,pc?&pc->position.x:nullptr);' in flat
assert 'boolwheelGuardActive=widthGuardProfile&&HkActive()&&!motion.flight&&!motion.rollover&&guardRange;' in flat
assert 'CountRange(widthGuardProfile&&HkActive(),guardRange,dt);' in flat
assert 'UInt32frame=DrivablesFrame();if(frame!=s_rangeFrame){s_rangeFrame=frame;if(s_rangeClock>=1.0f&&s_rangeFrames){' in flat
assert 'boolrelease=!wheelGuardActive||motion.airborne||motion.flight||rolloverActive;' in flat
#every ground query of the correction sits behind the guard, bar the flat tyre's own contact
guard=flat.index('if(wheelGuardActive){');end=flat.index('if(RestingVehicle::Eligible(c)){')
calls=[m.start() for m in re.finditer(r'MeasureWheel\w+\(',flat)]
assert len(calls)==5 and sum(1 for at in calls if guard<at<end)==4 and calls[0]<guard
assert 'suspension.deflate[w]>0&&wheelHit[w]' in flat[:guard]
assert 'drivables\\WheelGuardRange.h' in (ROOT/'DrivablesNVSE.vcxproj').read_text()
print('PASS wheel guard range: a sphere round the viewer, fails open, every guard query behind it')
