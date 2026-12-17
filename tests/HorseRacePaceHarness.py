"""exercise the mount profile adapter against the player's gait caps."""
from pathlib import Path
from tempfile import TemporaryDirectory
import configparser
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/Racing.cpp').read_text()
start = source.index('\t\tcar.mount = c.livingMount != 0;', source.index('static void ConfigureCar('))
end = source.index('\n\t\tcar.cycle = c.bicycle', start)
adapter = 'void ConfigureMount(RaceCore::Car& car, const Drivables::Config& c) {\n' + source[start:end] + '\n}'
profiles = configparser.ConfigParser(strict=False)
profiles.read(root / 'config/NewVegasDrivables.ini')
fields = {'fTopSpeed': 'topSpeed', 'fMountGallopAnimSpeed': 'mountGallopAnimSpeed',
          'fMountSprintThreshold': 'mountSprintThreshold', 'fMountCanterAnimSpeed': 'mountCanterAnimSpeed',
          'fMountCanterThreshold': 'mountCanterThreshold', 'fMountGallopThreshold': 'mountGallopThreshold',
          'fJumpVelocity': 'jumpVelocity', 'fMountAccel': 'mountAccel'}
cases = []
nouns = []
for name, profile in profiles.items():
    if profile.get('bLivingMount') != '1':
        continue
    noun = profile.get('sMountNoun', 'horse')
    nouns.append(noun)
    expected_jump = {'bighorner': 5.2, 'brahmin': 0.0, 'horse': 5.0}[noun]
    horse = 'true' if noun == 'horse' else 'false'
    assert profile.getfloat('fJumpVelocity') == expected_jump, name
    cases.append('{ Drivables::Config c; c.livingMount=1;\n' + '\n'.join(
        f'c.{field}={profile.getfloat(key)}f;' for key, field in fields.items()) + f'\nCheck(c,{horse}); }}')
assert sorted(nouns) == ['bighorner', 'brahmin'] + ['horse'] * 15
fixture = r'''
#include "drivables/HorseGaitPolicy.h"
#include "drivables/HorseExperiencePolicy.h"
#include "dynamics/RaceCore.h"
#include "drivables/RideBraking.h"
#include <cassert>
#include <cstdio>
using namespace RaceCore;
struct { bool horseGaitLadder=true; } s_cfgGlobal;
ADAPTER
void Check(Drivables::Config c, bool horse) {
    Car car;
    s_cfgGlobal.horseGaitLadder=true;
    ConfigureMount(car,c);
    float rungs[HorseGaitPolicy::kRungs]; HorseGaitPolicy::Caps(c,rungs);
    if (!horse) {
        assert(!HorseGaitPolicy::Enabled(c,true));
        assert(c.mountGallopAnimSpeed==0 && c.mountCanterAnimSpeed==0);
        float apex=c.jumpVelocity>0 ? c.jumpVelocity/9.81f : kJumpApexSeconds;
        for(bool ladder:{false,true}) {
            s_cfgGlobal.horseGaitLadder=ladder;
            ConfigureMount(car,c);
            assert(std::fabs(car.topSpeed*kUnits-c.topSpeed*.7f)<.001f);
            assert(car.topSpeed*kUnits<c.mountSprintThreshold);
            assert(std::fabs(car.jumpApexSeconds-apex)<.00001f);
            assert(car.braking<=c.mountAccel*.85f/kUnits+.0001f);
        }
        return;
    }
    assert(std::fabs(car.topSpeed*kUnits-rungs[3])<.001f);
    assert(std::fabs(car.topSpeed*kUnits-608.64f)<.01f);
    assert(car.topSpeed*kUnits<c.mountSprintThreshold);
    assert(std::fabs(car.jumpApexSeconds-5.0f/9.81f)<.00001f);
    assert(car.braking<=c.mountAccel*.85f/kUnits+.0001f);
    Track straight; straight.count=4; straight.length=400000; straight.halfWidth=420;
    straight.points[0]={0,0,0}; straight.points[1]={100000,0,0};
    straight.points[2]={100000,100000,0}; straight.points[3]={0,100000,0};
    float novice=Pace(straight,40000,car,{.5f,.5f,0,.5f});
    float expert=Pace(straight,40000,car,{1,1,1,1});
    assert(novice>7.6f && expert>8.6f && expert<=car.topSpeed);
    assert(novice<expert);
    s_cfgGlobal.horseGaitLadder=false;
    ConfigureMount(car,c);
    assert(std::fabs(car.topSpeed*kUnits-c.mountGallopAnimSpeed)<.001f);
    s_cfgGlobal.horseGaitLadder=true;
    c.mountCanterAnimSpeed=0;
    ConfigureMount(car,c);
    assert(std::fabs(car.topSpeed*kUnits-c.mountGallopAnimSpeed)<.001f);
}
int main() { CASES std::puts("horse race pace: 15 horses and two creature profiles, gallop cap, skill spread and legacy fallback passed"); }
'''.replace('ADAPTER', adapter).replace('CASES', '\n'.join(cases))
with TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / 'pace.cpp').write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O2', '-I', str(root), str(path / 'pace.cpp'), '-o', str(path / 'pace')], check=True)
    subprocess.run([str(path / 'pace')], check=True)
