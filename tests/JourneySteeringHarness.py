"""Check journey steering against the production bicycle control mapping."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
root=Path(__file__).resolve().parents[1]
def block(text, marker):
 start=text.index(marker); end=text.index("{",start)+1; depth=1
 while depth:
  depth+=(text[end]=="{")-(text[end]=="}"); end+=1
 return text[start:end]
source=(root/"Drivables.cpp").read_text()
gate="s_aiDriving && (s_cur->navigation.mode == kNav_Race || s_cur->rideSource == kRide_Journey)"
assert gate in source
prefix=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include "drivables/SteeringRuntime.h"
namespace Drivables {
'''+block(source,"\tfloat Approach(")+r'''
}
'''
checks=r'''
int main(){using namespace Drivables;using namespace DrivingDynamics;
 Config c;c.bicycle=c.balanceSteering=1;c.motorcycle=0;
 c.dynamicsFrontDistance=c.dynamicsRearDistance=43.029f;c.steerMax=24;c.steerMin=1.5f;
 c.steerLateralG=c.steerHighSpeedG=.45f;c.lateralGripScale=1;
 bool grounded[4]={true,true,true,true};float amount[4]={1,1,1,1};
 Parameters p;p.balanceSteering=true;p.frontDistance=p.rearDistance=43.029f/70;
 p.motorcycleBalanceSpeed=c.balanceSpeed;p.motorcycleBalanceFloor=c.balanceFloor;
 for(float speed:{.5f,1.5f,2.5f,4.f}) for(float demand:{-.8f,-.4f,.4f,.8f}){
  SteeringRuntime::State history;auto preset=ResolveMotorcycleControlPreset(c.handlingPreset,false);
  auto envelope=ResolveSteeringEnvelope(speed,.45f,.45f,c.steerBlendStart,c.steerBlendEnd,c.steerHighSpeedRate);
  float rack=-demand*SpeedSensitiveSteeringLimit(speed,(86.058f/70),envelope.lateralG,24,1.5f)*.0174532925f;
  auto f=SteeringRuntime::Advance(history,c,{speed,0,0,0},{1.f/60,demand,0,0,true,false,true},{grounded,amount});
  State motion;motion.forward=speed;
  auto feedForward=preset;feedForward.yawFeedback=feedForward.sideslipFeedback=0;
  auto output=MotorcycleRiderControl(motion,p,-f.wheelAngle,f.rider,envelope.lateralG,true,feedForward);
  if(std::fabs(output.steering-rack)>.001f){printf("bad rack speed %.1f demand %.1f wanted %.5f actual %.5f\n",speed,demand,rack,output.steering);return 1;}
 }
 puts("journey requests preserve wheel angle through the real bicycle input curve");
}
'''
with TemporaryDirectory() as d:
 cpp=Path(d)/"test.cpp";exe=Path(d)/"test";cpp.write_text(prefix+checks)
 for flags in (["-O2"],["-O1","-g","-fsanitize=address,undefined","-fno-omit-frame-pointer"]):
  subprocess.run(["g++","-std=c++17",*flags,"-I",str(root),str(cpp),str(root/"drivables/SteeringRuntime.cpp"),"-o",str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
