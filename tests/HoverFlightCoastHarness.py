"""Prove flight authority ends at the production riderless handoff and publication gates."""
from pathlib import Path
import subprocess
import tempfile
import sys

root = Path(__file__).resolve().parents[1]

def read(path):
    if len(sys.argv) == 3 and sys.argv[1] == '--baseline':
        return subprocess.check_output(['git', 'show', f'{sys.argv[2]}:{path}'], cwd=root, text=True)
    return (root / path).read_text()

parked = read('drivables/ParkedVehicles.cpp')
havok = read('drivables/HavokPhysics.cpp')
start = parked.index('\t\tslot->bank = *s_cur;')
end = parked.index('\t\tslot->state = UnoccupiedCoastState();', start)
handoff = parked[start:end]

def condition(source, marker):
    end = source.index(marker)
    start = source.rfind('if (', 0, end)
    return source[start + 3:source.index('{', start)].strip()

follow = condition(havok, '//authority inverted:')
prep = condition(havok, 'HkBisectSample("prep-in", veh);')
sink = condition(parked, 'slot.state.liftLoss += dt;')
code = r'''
#include "drivables/Config.h"
#include "dynamics/HoverBikeHop.h"
#include "dynamics/HoverBikeDodge.h"
#include "dynamics/FlightPlanner.h"
#include <cassert>
#include <cstdio>
using Drivables::Config;
using Drivables::UsesHoverBikeThrusters;
struct DriveActions {float throttle=0;};
struct Session {
 bool passiveMotion=false,driving=true,driveActive=true,aiDriving=false;
 bool flightAuthority=true,flightCmdValid=true,hoverClimbRequested=true;
 FlightPlanner::State flight;
 FlightPlanner::Command flightCmd;
 HoverBikeHop::State hoverHop;
 HoverBikeDodge::State hoverDodge;
 DriveActions actions;
 float hkLastContactAge=0,hoverAscend=140,hoverVertCmd=7;
} player,*s_cur=&player;
struct Slot {Session bank;} storage;
Config s_cfg;
bool s_airborne=true;
'''
code += 'void Handoff(Slot* slot){' + handoff + '}\n'
code += 'bool FollowPublishes(){return ' + follow + ';}\n'
code += 'bool PrepPublishes(){return ' + prep + ';}\n'
code += 'bool ForcesSink(){return ' + sink + ';}\n'
code += r'''
int main(){
 s_cfg.oneBody=1;s_cfg.hoverBike=1;s_cfg.motorcycle=1;
 player.flightCmd.linearVelocity={-10.99f,-21.33f,-7.97f};
 player.flight.plan.valid=true;player.flight.admitted=true;player.actions.throttle=1;
 player.hoverDodge.active=true;player.hoverDodge.remaining=.3f;
 assert(FollowPublishes() && PrepPublishes());
 Handoff(&storage);s_cur=&storage.bank;
 assert(!s_cur->flightAuthority && !s_cur->flightCmdValid && !s_cur->flight.plan.valid);
 assert(!HoverBikeDodge::Busy(s_cur->hoverDodge) && s_cur->hoverDodge.remaining==0);
 assert(!s_cur->flight.admitted && s_cur->flightCmd.linearVelocity.x==0);
 assert(s_cur->hoverAscend==0 && s_cur->hoverVertCmd==0 && !s_cur->hoverClimbRequested);
 assert(s_cur->actions.throttle==0 && s_cur->passiveMotion && !s_cur->driveActive);
 assert(player.flightCmd.linearVelocity.x==-10.99f && player.flightAuthority);
 assert(!FollowPublishes() && !PrepPublishes());
 //a stale copied command is rejected even if another path forgot to clear its flags
 s_cur->flightAuthority=s_cur->flightCmdValid=true;
 assert(!FollowPublishes() && !PrepPublishes());
 s_cur->driveActive=true;assert(!FollowPublishes() && !PrepPublishes());
 s_cur->passiveMotion=false;s_cur->driveActive=false;
 assert(!FollowPublishes() && !PrepPublishes());
 s_cur->driveActive=true;assert(FollowPublishes() && PrepPublishes());
 assert(!ForcesSink());
 s_airborne=false;assert(!ForcesSink());
 s_airborne=true;s_cfg.rotorcraftPresentation=1;assert(ForcesSink());
 s_cfg.hoverBike=0;assert(!ForcesSink());
 puts("PASS flight coast handoff, stale-command rejection, active remount and native hoverbike descent");
}
'''
with tempfile.TemporaryDirectory(prefix='flight-coast-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(code)
    for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
        exe = path / name
        subprocess.run(['g++', '-std=c++17', '-I', str(root), *flags, str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
