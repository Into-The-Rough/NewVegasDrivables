"""Every ai horse ride takes its gait and cap from the navigation cruise and governed pace."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]


def block(source, marker):
    start = source.index(marker)
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


core = (root / 'Drivables.cpp').read_text()
ai_mount = block(core, 'static void UpdateAiLivingMount(')
reins = ai_mount[ai_mount.index('LivingMount::Input command = AiMountReins::Reins({'):]
reins = reins[:reins.index('});') + 3]
assert 's_actions.steer, s_cur->navigation.cruise, s_actions.boost,' in reins
assert 'planarMotion' not in reins
assert 's_actions.pace' in reins
assert 'kRide_Companion' not in reins
assert 'command.cap' not in ai_mount
player = block(core, 'static void UpdateLivingMount(')
assert 'AiMountReins' not in player

adapter = (root / 'drivables/AiMountReins.h').read_text()
assert 'if (a.pace > 0 && !(a.reverse > 0) && !(a.brake > 0)) {' in adapter
assert 'in.brake = 0' not in adapter
assert 'in.cap = a.pace * 70.0f;' in adapter

navigation = block((root / 'drivables/RideNavigation.cpp').read_text(), 'DriveActions Controls(')
assert 'cmd.pace = wc.pace;' in navigation
assert navigation.index('a.pace = cmd.pace;') > navigation.index('a.steer = cmd.steer;')

traffic = (root / 'drivables/Traffic.cpp').read_text()
spawn = block(traffic, 'bool SpawnRide(')
cruise = block(traffic, 'static float RideCruise(TESObjectREFR* veh)')
assert 'HorseGaitPolicy::CruiseMS(*profile, rung, s_cfgGlobal.horseGaitLadder)' in cruise and 'IsLivingMountActor(veh)' in cruise
# a horse drawing a cart rides its own slower rung, one without rides iHorseGait
assert 'UInt32 rung = veh && Trailer::TrailerOf(veh->refID) ? s_horseTowGait : s_horseGait;' in cruise
assert 'request.cruise = RideCruise(veh);' in spawn
assert spawn.index('request.cruise =') < spawn.index('StartRide(request, &error)')
# a parked traffic horse remounts on the same rung it spawned with
assert 'request.cruise = RideCruise(request.vehicle);' in block(traffic, 'bool AdoptRemount(RideRequest& request)')
assert traffic.count('HorseGaitPolicy::CruiseMS(') == 1
settings = block(traffic, 'static void ReadSettings()')
assert 'GetPrivateProfileIntA("Traffic", "iHorseGait", 2, path)' in settings
assert 's_horseGait = horseGait < 1 ? 1 : horseGait > 3 ? 3 : (UInt32)horseGait;' in settings
assert 'GetPrivateProfileIntA("Traffic", "iHorseTowGait", 1, path)' in settings
assert re.sub(r'\s+', '', 's_horseTowGait = horseTowGait < 1 ? 1 : horseTowGait > 3 ? 3 : (UInt32)horseTowGait;') in re.sub(r'\s+', '', settings)
# the cart pairs before the ride's cruise is taken, so a towing horse starts at its rung
assert spawn.index('TowedRigs::Attach(') < spawn.index('request.cruise = RideCruise(veh);')
# a horse that loses its cart goes back to the rung it rides without one
tracked = block(traffic, 'static void UpdateTracked(PlayerCharacter* pc)')
assert 'if (IsLivingMountActor(veh)) SetRideCruise(car.vehID, RideCruise(veh));' in tracked

# one ladder flag, the global one: a profile copy taken before a live reload is never read
policy = (root / 'drivables/HorseGaitPolicy.h').read_text()
assert 'horseGaitLadder' not in policy and 'CruiseMS(const Drivables::Config& c, unsigned rung, bool ladder)' in policy
assert 'FreeTop(config, tuning.gaitLadder)' in (root / 'drivables/RideNavigation.cpp').read_text()
assert 'bool gaitLadder = true;' in (root / 'drivables/RideNavigation.h').read_text()
drive = block(core, 'static DriveActions AiDriveActions(TESObjectREFR* veh, float dt)')
assert 's_cfgGlobal.chaseLeash, s_cfgGlobal.horseGaitLadder}' in drive
readers = [line for path in [root / 'Drivables.cpp', *sorted((root / 'drivables').glob('*.cpp')), *sorted((root / 'drivables').glob('*.h'))]
           for line in path.read_text().splitlines() if 'horseGaitLadder' in line]
assert all('s_cfgGlobal.horseGaitLadder' in line or 'c.horseGaitLadder = value != 0' in line
           or 'bool horseGaitLadder = true;' in line for line in readers), readers

ini = (root / 'config/DrivablesTraffic.ini').read_text()
match = re.search(r'^;(.*)\niHorseGait=(\d+)$', ini, re.M)
assert match and match.group(2) == '2' and '2 canter' in match.group(1)
tow = re.search(r'^;(.*)\niHorseTowGait=(\d+)$', ini, re.M)
assert tow and tow.group(2) == '1' and 'cart' in tow.group(1)
print('PASS ai horse reins carry the cruise and pace for every ride, traffic horses canter by default, trot while they draw a cart')
