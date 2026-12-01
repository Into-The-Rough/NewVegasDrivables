"""Rain leaves less grip: dry is untouched, every wheel and planner reads one wetness, mounts keep theirs."""
from pathlib import Path
import re
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
def flat(path):return re.sub(r'\s+','',(ROOT/path).read_text())
source=r'''
#include "drivables/RoadWetness.h"
#include "dynamics/RaceCore.h"
#include <cassert>
#include <cmath>
using namespace Drivables;
static bool Near(float a,float b){return std::fabs(a-b)<1e-5f;}
int main(){
 RoadWetness::Tuning t;
 //dry ground costs nothing on any surface, for the tyres, the planners and the steering cap
 RoadWetness::g_amount=0;
 for(unsigned s=0;s<6;++s)assert(RoadWetness::Grip(s)==1.0f);
 assert(RoadWetness::PlanningGrip()==1.0f&&RoadWetness::SteeringGrip(true)==1.0f);
 //soaked ground leaves each surface its tuned share, an unknown class reads as soft
 RoadWetness::g_amount=1;
 for(unsigned s=0;s<4;++s)assert(Near(RoadWetness::Grip(s),t.grip[s])&&t.grip[s]<1);
 assert(Near(RoadWetness::Grip(9),t.grip[0]));
 //planners take the road's whole loss, the steering cap gives up its share and no more
 assert(Near(RoadWetness::PlanningGrip(),t.grip[1]));
 assert(Near(RoadWetness::SteeringGrip(true),1+(t.grip[1]-1)*t.steeringShare));
 //a boat, a hover ride or a wing steers the same in the rain
 assert(RoadWetness::SteeringGrip(false)==1.0f);
 RoadWetness::g_tuning.steeringShare=.5f;
 assert(RoadWetness::SteeringGrip(true)>RoadWetness::PlanningGrip()&&RoadWetness::SteeringGrip(true)<1);
 RoadWetness::g_tuning.steeringShare=0;assert(RoadWetness::SteeringGrip(true)==1.0f);
 RoadWetness::g_tuning=t;
 RoadWetness::g_amount=.5f;
 assert(Near(RoadWetness::Grip(1),1+(t.grip[1]-1)*.5f));
 //rain soaks and a dry spell dries at their own rates, inside 0 to 1
 float amount=0;
 for(unsigned i=0;i<10;++i)amount=RoadWetness::Advance(amount,true,t.soakSeconds/10,t);
 assert(Near(amount,1));
 assert(RoadWetness::Advance(1,true,5,t)==1&&RoadWetness::Advance(0,false,5,t)==0);
 float drying=RoadWetness::Advance(1,false,t.drySeconds/4,t);
 assert(Near(drying,.75f)&&t.drySeconds>t.soakSeconds);
 t.soakSeconds=0;assert(RoadWetness::Advance(0,true,.01f,t)==1);
 //a soaked road lends the wheelspin governor in its tuned share, a dry one lends none
 RoadWetness::g_amount=0;assert(RoadWetness::TractionAid()==0.0f);
 RoadWetness::g_amount=1;assert(RoadWetness::TractionAid()==RoadWetness::g_tuning.tractionAid&&RoadWetness::g_tuning.tractionAid>0);
 RoadWetness::g_amount=.5f;assert(Near(RoadWetness::TractionAid(),.5f*RoadWetness::g_tuning.tractionAid));
 //a racer's grip starts dry
 assert(RaceCore::Car().grip==1.0f);
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='road-wetness-') as tmp:
 cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test';cpp.write_text(source)
 subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I'+str(ROOT),str(cpp),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
#the one place a surface class becomes friction reads the wetness before its clamp
friction=flat('drivables/WheelSurfaceRuntime.cpp')
assert friction.index('friction*=RoadWetness::Grip(surface);')<friction.index('if(friction<0.05f)friction=0.05f;')
assert '*RoadWetness::SteeringGrip(UsesTyreContact(c))' in flat('drivables/SteeringRuntime.cpp')
#wheels plan their stops against the road, a mount's stop is its own
braking=flat('drivables/RideBraking.h')
assert braking.index('if(c.livingMount)')<braking.index('*RoadWetness::PlanningGrip()')
race=flat('drivables/Racing.cpp')
assert 'car.grip=c.livingMount?1.0f:RoadWetness::PlanningGrip();' in race
assert re.search(r'car\.cornerAcceleration=\(std::max\)\(1\.0f,[^;]*\*car\.grip\);',race)
assert 'input.surfaceFriction[w]=RoadWetness::Grip(1);' in race
assert race.count('RoadWetness::SteeringGrip(UsesTyreContact(c))')==1 and race.count('RoadWetness::SteeringGrip(')==1
core=flat('dynamics/RaceCore.h')
assert '*car.grip:car.cornerAcceleration*' in core and '(5.5f+1.0f*p.skill)*car.grip' in core and '12*car.grip' in core
for path in ['drivables/JourneyNavigation.cpp','drivables/LaneRuntime.cpp']:
 assert '*RoadWetness::SteeringGrip(UsesTyreContact(config))' in flat(path),path
#every wheeled drive but the sim preset's is lent the governor, the core blends its cut by the share lent
whole=flat('Drivables.cpp')
assert 'if(s_cfg.handlingPreset!=DrivingDynamics::kHandlingSim)input.tractionAid=RoadWetness::TractionAid();' in whole
dynamics=flat('dynamics/DynamicsCore.h')
assert 'floatgoverned=p.tractionControl?1.0f:Clamp(input.tractionAid,0,1);' in dynamics
assert 'if(governed>0&&!p.motorcycle&&!AllWheelDrive::Enabled(p)&&input.throttle>0.05f){' in dynamics
ini=(ROOT/'mod/config/DrivablesWeather.ini').read_text()
assert float(re.search(r'^fWetTractionAid=([0-9.]+)$',ini,re.M).group(1))==float(re.search(r'tractionAid = ([0-9.]+)f',(ROOT/'drivables/RoadWetness.h').read_text()).group(1))
assert 'input.tractionAidSlipQ=RoadWetness::g_tuning.tractionSlip;' in whole
#a profile's own hold comes down to the lent one by the share lent and never goes up, a hold of nothing governs nothing
assert 'floatlentHold=input.tractionAidSlipQ<p.tractionSlipQ?input.tractionAidSlipQ:p.tractionSlipQ;' in dynamics
assert 'floathold=p.tractionControl?p.tractionSlipQ+(lentHold-p.tractionSlipQ)*Clamp(input.tractionAid,0,1):input.tractionAidSlipQ;' in dynamics
assert 'floattarget=hold*patch.capacity/patch.slipGain;if(target<launch)target=launch;if(!(target>0))continue;' in dynamics
assert float(re.search(r'^fWetTractionSlip=([0-9.]+)$',ini,re.M).group(1))==float(re.search(r'tractionSlip = ([0-9.]+)f',(ROOT/'drivables/RoadWetness.h').read_text()).group(1))
print('PASS dry ground is untouched, soaked ground scales tyres, steering cap and planners, mounts keep their stop')
