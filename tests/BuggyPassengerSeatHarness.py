"""The buggy's passenger sits at the point accepted in game, whatever the driver's seat point is."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
rider = (root / 'drivables/RiderAnim.cpp').read_text()
case = re.search(r'case kFormID_ApocalypticBuggyBaseLow:\s*seat = \{\s*([-\d.]+)f?,\s*([-\d.]+)f?,\s*([-\d.]+)f?\s*\};', rider)
assert case, 'buggy driver seat point not found'
driver = [float(value) for value in case.groups()]
ini = (root / 'config/NewVegasDrivables.ini').read_text()
section = ini[ini.index('[Vehicle1]'):ini.index('[Vehicle2]')]
assert 'sName=Apocalyptic Buggy' in section or re.search(r'000ADB', section), 'Vehicle1 is not the buggy'
assert not re.search(r'^fDriverSeat', section, re.M), 'the buggy names its own driver seat, read it from there'


def key(name):
    found = re.findall(r'^%s=([-\d.]+)$' % name, section, re.M)
    assert len(found) == 1, name
    return float(found[0])


seat = (driver[0] + key('fPassengerFwdOffset'), driver[1] + key('fPassengerSideOffset'), driver[2] + key('fPassengerZOffset'))
#raised to 58 in game, a driver refit must carry the passenger offset with it
assert seat == (-60.0, 0.0, 58.0), 'buggy passenger seat %s, accepted (-60, 0, 58)' % (seat,)
assert key('fPassengerYawOffset') == 180.0
print('PASS buggy passenger seat (-60, 0, 58) facing back, driver seat point %s' % (tuple(driver),))
