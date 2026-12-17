#!/usr/bin/env python3
"""Mount charge: a ramming mount at a sprint shoves hulls by its share of the weight, unseats open riders, and throws bodies aside."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
config = (root / 'drivables/Config.h').read_text()
keys = (root / 'drivables/ConfigKeys.cpp').read_text()
combat = (root / 'drivables/VehicleCombat.cpp').read_text()
charge = (root / 'drivables/MountCharge.cpp').read_text()
push = (root / 'drivables/RunOverPush.cpp').read_text()
ini = (root / 'config/NewVegasDrivables.ini').read_text(encoding='utf-8', errors='replace')
project = (root / 'DrivablesNVSE.vcxproj').read_text()

assert 'float mountRamMass = 0;' in config
assert re.search(r'key == "fMountRamMass"\) \{\s*c\.mountRamMass = \(float\)atof\(val\.c_str\(\)\);', keys)
assert 'a ramming mount needs a sprint gait' in keys
for name in ('MountCharge.cpp', 'MountCharge.h', 'MountChargePolicy.h'):
    assert project.count('drivables\\%s"' % name) == 1, name

run_over = combat[combat.index('void UpdateRunOver('):]
collect = run_over[:run_over.index('float hitSpeed')]
assert 'if (mount && OneBody::IsHull(hit->refID))' in collect
assert collect.index('OneBody::IsHull(hit->refID)') < collect.index('if (!hit->IsActor()) continue;')
strike = run_over.index('MountCharge::Strike(ResolveVehicleRef(), hulls, numHulls, hitSpeed, forwardX, forwardY, s_cfg);')
assert run_over.index('ProvokeRider(survivor->refID') < strike
assert 's_cur != session' in run_over[strike - 160:strike]
assert 'MountChargePolicy::ThrowDirection(' in run_over and 'RunOverPush::Hit(victim, src, launch, throwX, throwY' in run_over

assert 'Charging(speed, c.mountSprintThreshold, c.mountRamMass)' in charge
hull = charge[charge.index('void StrikeHull('):charge.index('void Strike(TESObjectREFR*')]
assert hull.index('OneBody::Bump(hullID, speed)') < hull.index('body->motion.bodyMassInv') < hull.index('HkApplySpeedChange(')
assert 'criticalOperationsLockCount' in hull and 'HasExposedRider(*profile)' in hull
unseat = charge[charge.index('bool Unseat('):charge.index('void StrikeHull(')]
assert unseat.index('RobbedRider::Answer(') < unseat.index('AiRiderThrow::Queue(') < unseat.index('OneBody::SettleAfterRide(')
assert hull.count('AiSessionMotion(') == 1
for exempt in ('kRide_Companion', 'kRide_Race'):
    assert hull.index(exempt) < hull.index('Thud(') < hull.index('Unseats(change)') < hull.index('HkApplySpeedChange(')

#the push channel starts a body at the displacement's length in units a second, the shove asks for the launch speed itself
assert 'NiVector3 disp(forwardX * launchMS * 70.0f, forwardY * launchMS * 70.0f, 0);' in push
assert 'kShoveTime, forwardY' not in push

bighorner = ini[ini.index('[Vehicle66]'):ini.index('[Vehicle67]')]
values = dict(re.findall(r'^(\w+)=([^\n;]*)', bighorner, re.M))
assert float(values['fMountRamMass']) > 0 and float(values['fMountSprintThreshold']) > 0
#its run floors people, its walk does not, and only its sprint rams hulls
assert float(values['fMountRunThreshold']) < float(values['fRunOverDamageMinSpeed']) < float(values['fMountRunAnimSpeed'])
assert float(values['fMountRunAnimSpeed']) < float(values['fMountSprintThreshold'])
for section in re.split(r'^\[', ini, flags=re.M)[1:]:
    if section.startswith('Vehicle66]'):
        continue
    assert not re.search(r'^fMountRamMass=', section, re.M), section[:12]

harness = r'''
#include "drivables/MountChargePolicy.h"
#include <cassert>
#include <cmath>
#include <initializer_list>
using namespace Drivables::MountChargePolicy;
int main(){
 //no ram weight, no sprint gait or less than a sprint is no charge
 assert(!Charging(450,350,0)&&!Charging(450,0,700)&&!Charging(349,350,700)&&Charging(350,350,700)&&Charging(450,350,700));
 //the hull leaves with the ram weight's share of the pace: a car a little, a motorbike a lot, a lorry hardly
 float car=HullSpeedChange(450,700,1500),bike=HullSpeedChange(450,700,220),lorry=HullSpeedChange(450,700,9000);
 assert(std::fabs(car-450.f/70*700/2200)<1e-4f);
 assert(car>1.5f&&car<2.5f&&bike>4.f&&bike<450.f/70&&lorry<0.5f);
 assert(HullSpeedChange(450,0,1500)==0&&HullSpeedChange(0,700,1500)==0&&HullSpeedChange(450,700,0)==0);
 assert(Unseats(bike)&&!Unseats(lorry)&&Unseats(kUnseatSpeedChange));
 //a body is thrown to the side it stands on, further the nearer the flank, and never straight down the path
 for(float yaw:{0.f,0.7f,2.4f,-1.9f}){
  float fx=std::sin(yaw),fy=std::cos(yaw),rx=fy,ry=-fx;
  for(float side:{-60.f,-38.f,-10.f,0.f,10.f,38.f,60.f}){
   float x=0,y=0;
   ThrowDirection(fx,fy,fx*50+rx*side,fy*50+ry*side,38,x,y);
   assert(std::fabs(x*x+y*y-1)<1e-4f);
   float along=x*fx+y*fy,across=x*rx+y*ry;
   assert(along>0.7f);
   assert(side<0?across<-0.3f:across>0.3f);
   assert(std::fabs(across)<=0.7072f);
  }
  float nearX=0,nearY=0,farX=0,farY=0;
  ThrowDirection(fx,fy,fx*50+rx*15,fy*50+ry*15,38,nearX,nearY);
  ThrowDirection(fx,fy,fx*50+rx*38,fy*50+ry*38,38,farX,farY);
  assert(farX*rx+farY*ry>nearX*rx+nearY*ry);
 }
 return 0;
}
'''
with TemporaryDirectory(prefix='mount-charge-') as folder:
    cpp = Path(folder) / 'test.cpp'
    cpp.write_text(harness)
    exe = Path(folder) / 'test'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('mount charge: sprint gate, weight share, unseat, sideways throw, shove speed, wiring and the Bighorner profile hold')
