"""Exercise production timer ownership against a native-call boundary double."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
root = Path(__file__).resolve().parents[1]
source = (root/'drivables/JumpSlowMotion.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
source = source.replace('(float*)0x11AC3A4', '&target').replace('(float*)0x11AC3A0', '&current')
prefix = r'''
#include "drivables/JumpSlowMotion.h"
#include "camera/CameraMotionPolicy.h"
#include <cmath>
#include <cassert>
#include <cstdio>
static float target=1,current=1; static int calls=0; static char immediate=0;
struct TimeGlobal { static TimeGlobal* Get(){static TimeGlobal timer;return &timer;} };
template<class T> T ThisCall(UInt32 address,TimeGlobal* timer,float value,char snap){
 assert(address==0xAA4DB0 && timer==TimeGlobal::Get());++calls;immediate=snap;
 target=value;if(snap)current=value;
}
namespace Drivables { void Log(const char*,...){} }
'''
test = r'''
int main(){
 using namespace Drivables;using namespace JumpSlowMotion;
 Config c;c.cameraMotion=0;c.cameraJumpSlowmoEnabled=1;c.slowmoJump=.25f;
 c.slowmoMinAir=.1f;c.slowmoMinVz=1;c.slowmoMaxTime=3;
 State s;Frame f{false,false,true,false,1,5};
 Advance(s,c,f,.02f);assert(s.slowmoOn&&calls==1&&immediate==1&&current==.25f);
 f.airborne=false;Advance(s,c,f,.03125f);assert(s.slowmoOn&&s.slowmoLinger==.125f);
 Advance(s,c,f,.03125f);assert(!s.slowmoOn&&s.slowmoSpent&&calls==2&&!immediate&&target==1);
 f.airborne=true;Advance(s,c,f,.02f);assert(!s.slowmoOn);
 f.airborne=false;Advance(s,c,f,1.6f);assert(!s.slowmoSpent);
 f.airborne=true;current=1;Advance(s,c,f,.02f);assert(s.slowmoOn);
 target=.5f;int saved=calls;Release(s,c);assert(!s.slowmoOn&&target==.5f&&calls==saved);
 Advance(s,c,f,.02f);assert(!s.slowmoOn&&calls==saved);
 for(int gate=0;gate<8;++gate){
  s={};target=current=1;f={false,false,true,false,1,5};Config blocked=c;
  if(gate==0)f.passive=true;if(gate==1)f.ai=true;if(gate==2)f.tumbling=true;
  if(gate==3)blocked.hopper=true;if(gate==4)blocked.boat=true;
  if(gate==5)blocked.fixedWing=true;if(gate==6)blocked.cameraMotion=1;
  if(gate==7)blocked.cameraJumpSlowmoEnabled=0;
  Advance(s,blocked,f,.02f);assert(!s.slowmoOn&&calls==saved);
 }
 s={};f={false,false,true,false,1,5};Advance(s,c,f,.02f);
 State other;Release(other,c);assert(s.slowmoOn&&target==.25f);
 current=0;Advance(s,c,f,.16f);assert(s.slowmoSpent&&!s.slowmoOn&&target==1);
 s={};current=1;Advance(s,c,f,.02f);f.passive=true;c.cameraMotion=2;
 Advance(s,c,f,.1f);assert(s.slowmoOn);
 f.passive=false;Advance(s,c,f,.1f);assert(!s.slowmoOn&&target==1);
 puts("jump slow-motion: ownership, native arguments, real time, gating and bank isolation PASS");
}
'''
with TemporaryDirectory() as folder:
 cpp=Path(folder)/'slowmo.cpp';cpp.write_text(prefix+source+test)
 for flags in [['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']]:
  exe=Path(folder)/'slowmo'
  subprocess.run(['g++','-std=c++17',*flags,'-I',str(root),str(cpp),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
