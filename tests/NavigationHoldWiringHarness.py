"""Every navigation controller a ride can run hears the session's seat and action holds."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]


def block(source, marker):
    start = source.index(marker)
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


controls = block((root / 'drivables/RideNavigation.cpp').read_text(), 'DriveActions Controls(')
hold = controls.index('bool held = ride.dismountStage || HorseMount::AiMountClipActive(index)')
assert 'HorseMount::AiDismountClipActive(index)' in controls[hold:hold + 200]
assert controls.index('bool actionActive = HorseMount::AiActionActive(index);') > hold
held = 'held || actionActive'
race = controls.index('Racing::Controls(veh->refID, a, dt, ' + held + ')')
assert hold < race
assert 'state.formation, veh->position.x, veh->position.y, motion.heading,' in controls
assert 'tuning, dt, held, actionActive);' in controls
assert 'target, feelers, tuning, dt, ' + held + ');' in controls
assert 'in.held = ' + held + ';' in controls
assert controls.index('in.held = ' + held + ';') < controls.index('WanderSteer::Step(state.wander, in)')
assert 'motion.measuredSpeed, cruise, dt, ' + held + ', turn);' in controls
assert controls.count('UInt32 index = ride.index;') == 1

racing = (root / 'drivables/Racing.cpp').read_text()
race_controls = block(racing, 'bool Controls(UInt32 vehicle, DriveActions& actions, float dt, bool held)')
command = race_controls.index('Command cmd = RoadCommand(r, traffic, count, dt);')
assert race_controls.index('if (held) r.brain.stuck = 0;') > command
assert 'bool held = false' in (root / 'drivables/Racing.h').read_text()
print('PASS ride navigation hands the seat and action hold to formation, chase, wander, route and race')
