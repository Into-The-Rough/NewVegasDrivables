"""Exercise the pickup tune against the production buggy profile and driving model."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root/'drivables/HordePickups.cpp').read_text()
tune = source[source.index('\tvoid TuneBoost('):source.index('\n\tstatic void Step(')]
fixture = r'''
#define main FleetMain
#include "tests/FleetCalibration.cpp"
#undef main
#include "drivables/ProfileConfig.h"
#include "drivables/ConfigKeys.h"
#include <cassert>
void Log(const char*,...) {}
bool active=true;
bool BoostFor(unsigned id) {return active && id==123;}
'''
tests = r'''
struct Sample {float early=0, finish=0, after=0;};
Sample Drive(const Parameters& base,float grip,int mode,int hz,float warmup) {
 State s;Reset(s,base);FrameInput in;in.dt=1.f/hz;
 in.integrate=in.drivetrain=in.positivePowerAllowed=in.engineOn=true;
 in.throttle=in.driveDirection=1;SetSupport(in,base,grip);Sample result;
 for(int frame=0;frame<(warmup+16)*hz;++frame) {
  auto p=base;bool pickup=frame>=warmup*hz && frame<(warmup+8)*hz;
  in.boost=pickup && mode;
  if(mode==1 && pickup){p.boostTorque=2;p.aeroDrag*=.7f;}
  if(mode==2)TuneBoost(123,p,pickup);
  in.loadTargetLong=s.contactAccelerationLong;in.loadTargetLat=s.contactAccelerationLat;
  assert(StepFrame(s,p,in));assert(std::isfinite(s.forward));
  assert(s.nanCount==0 && s.negativeLoadCount==0 && s.capacityCount==0);
  if(frame==(warmup+2)*hz-1)result.early=s.forward;
  if(frame==(warmup+8)*hz-1)result.finish=s.forward;
 }
 result.after=s.forward;return result;
}
int main() {
 Drivables::Config c;bool found=false;
 for(const auto& profile:ReadProfiles("config/NewVegasDrivables.ini"))if(profile.section=="Vehicle1") {
  found=true;for(const auto& kv:profile.value)Drivables::ApplyKey(c,kv.first,kv.second,true);
 }
 assert(found && c.engineTorque==228);
 auto base=Drivables::BuildDynamicsParameters(c);
 auto unchanged=[&](unsigned id,bool engaged){auto p=base;TuneBoost(id,p,engaged);
  assert(p.boostTorque==base.boostTorque && p.clutchCapacity==base.clutchCapacity
   && p.engineMaxRPM==base.engineMaxRPM && p.aeroDrag==base.aeroDrag
   && p.shiftUpLightRPM==base.shiftUpLightRPM && p.shiftUpFullRPM==base.shiftUpFullRPM);};
 unchanged(124,true);unchanged(123,false);active=false;unchanged(123,true);active=true;
 for(int hz:{30,75,144})for(float grip:{c.gripHard,c.gripSoft})for(float warmup:{0.f,12.f,35.f}) {
  auto normal=Drive(base,grip,0,hz,warmup),old=Drive(base,grip,1,hz,warmup),now=Drive(base,grip,2,hz,warmup);
  printf("%d Hz grip %.2f start %.0fs: old/new at 2s %.2f/%.2f, at 8s %.2f/%.2f m/s; coast-down %.2f\n",
   hz,grip,warmup,old.early,now.early,old.finish,now.finish,now.after);
  assert(now.finish>old.finish*1.15f && now.finish>normal.finish*1.35f);
  if(warmup>0)assert(now.early>old.early+2);
  assert(now.finish<55 && now.after<now.finish && now.after<36);
 }
 puts("horde boost: stronger acceleration, speed headroom, expiry, inactive/wrong-ride isolation and numerical checks passed");
}
'''
with TemporaryDirectory(prefix='horde-boost-') as tmp:
    cpp=Path(tmp)/'boost.cpp';cpp.write_text(fixture+tune+tests);exe=Path(tmp)/'boost'
    subprocess.run(['g++','-std=c++17','-O2','-I',str(root),'-include','tests/msvc_compat.h',
                    str(cpp),'drivables/ProfileConfig.cpp','drivables/ConfigKeys.cpp','-o',str(exe)],cwd=root,check=True)
    subprocess.run([str(exe)],cwd=root,check=True)
