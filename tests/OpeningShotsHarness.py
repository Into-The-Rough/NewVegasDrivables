"""Rounds at a hull walked contact by contact through the sealed cab policy: the jeep's screen frame and the DeSoto's door panes."""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))

import numpy as np

import validate_jeep_army as jeep

N = jeep.N
REACH = 96.0
#a seated chest and head stand in for an occupant's bones, the engine reads the real ones off the ray
BODY = 10.0
failures = []


def check(ok, message):
    if not ok:
        failures.append(message)


def function(source, signature):
    begin = source.index(signature)
    end = source.index('{', begin) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


def squash(text):
    return re.sub(r'\s+', '', text)


def build(tmp):
    binary = Path(tmp) / 'opening-shots'
    subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-O1', '-g',
        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-include', str(ROOT / 'tests/msvc_compat.h'),
        '-I', str(ROOT), str(ROOT / 'tests/OpeningShotsHarness.cpp'), '-o', str(binary)], check=True)
    return binary


def crossings(tris, origin, direction):
    a, e1, e2 = tris[:, 0], tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]
    h = np.cross(direction, e2)
    det = np.einsum('ij,ij->i', e1, h)
    ok = np.abs(det) > 1e-9
    inv = np.where(ok, 1 / np.where(ok, det, 1), 0)
    s = origin - a
    u = np.einsum('ij,ij->i', s, h) * inv
    q = np.cross(s, e1)
    v = (q @ direction) * inv
    t = np.einsum('ij,ij->i', e2, q) * inv
    return t[ok & (u >= -1e-6) & (v >= -1e-6) & (u + v <= 1 + 1e-6) & (t >= 0)]


def nearest(shapes, origin, direction, start, only=None, skip=()):
    best = (np.inf, None)
    for name, tris in shapes:
        if name in skip or (only is not None and name not in only):
            continue
        t = crossings(tris, origin, direction)
        t = t[t >= start]
        if t.size and t.min() < best[0]:
            best = (float(t.min()), name)
    return best


def sphere(centre, origin, direction):
    back = centre - origin
    along = back @ direction
    gap = back @ back - along * along
    if along < 0 or gap > BODY * BODY:
        return np.inf
    return float(along - np.sqrt(BODY * BODY - gap))


class Car:
    def __init__(self, path):
        self.root = jeep.load(jeep.MESHES / path).roots[0]
        body = next(b for b in self.root.tree() if isinstance(b, N.bhkRigidBody))
        self.pieces = list(body.shape.sub_shapes)
        self.shapes = jeep.visible_triangles(self.root)

    def row(self, start, through, lost=(), seated=()):
        """a round from start through a point: the numbers SealedCab::RayContact works from"""
        origin = np.array(start, dtype=float)
        direction = np.array(through, dtype=float) - origin
        direction /= np.linalg.norm(direction)
        contacts = sorted(float(e) for e in (jeep.hull_entry(p, origin, direction) for p in self.pieces)
            if e is not None)
        first = contacts[0] if contacts else 0.0
        pane = nearest(self.shapes, origin, direction, first - REACH, only=lost)[0]
        solid, name = nearest(self.shapes, origin, direction, first - REACH, skip=lost)
        muzzle = nearest(self.shapes, origin, direction, 0.0, skip=lost)[0]
        bone = min([sphere(np.array(c, dtype=float), origin, direction) for c in seated], default=np.inf)
        return {'lost': len(lost), 'contacts': contacts, 'pane': pane, 'solid': solid, 'name': name, 'muzzle': muzzle,
            'bone': bone}


def text(value):
    return 'inf' if not np.isfinite(value) else f'{value:.4f}'


def walk(binary, rows):
    lines = [' '.join([str(r['lost']), str(len(r['contacts'])), *(text(c) for c in r['contacts']), text(r['pane']),
        text(r['solid']), text(r['muzzle']), text(r['bone'])]) for r in rows]
    out = subprocess.run([str(binary)], input='\n'.join(lines) + '\n', capture_output=True, text=True, check=True)
    return out.stdout.split('\n')[:len(rows)]


def run_cases(binary, label, car, cases):
    rows = [car.row(c['start'], c['through'], c.get('lost', ()), c.get('seated', ())) for c in cases]
    for case, row, outcome in zip(cases, rows, walk(binary, rows)):
        where = ''
        if outcome.startswith('stop'):
            contact = row['contacts'][int(outcome.split()[1])]
            where = f", {row['name']} {row['solid'] - contact:+.1f} from that contact"
            if 'named' in case:
                check(row['name'] is not None and row['name'].startswith(case['named']),
                    f"{label} {case['name']}: stopped before {row['name']}, expected {case['named']}")
            if 'within' in case:
                check(abs(row['solid'] - contact) <= case['within'],
                    f"{label} {case['name']}: stopped {row['solid'] - contact:+.1f} from the shown surface")
        print(f"{label} {case['name']}: {outcome} (contacts {[round(c, 1) for c in row['contacts']]}, lost pane "
            f"{text(row['pane'])}, shown {text(row['solid'])}, bone {text(row['bone'])}{where})")
        check(outcome == case['expect'], f"{label} {case['name']}: {outcome}, expected {case['expect']}")
        if 'contacts' in case:
            check(len(row['contacts']) == case['contacts'],
                f"{label} {case['name']}: {len(row['contacts'])} hull contacts, expected {case['contacts']}")


def jeep_cases():
    pane = ('JeepArmyGlass_Front',)
    def seated(x, y):
        return (x, y, 80.0), (x - 4.0, y, 104.0)

    driver, front, rear_left, rear_right = seated(-55, 36), seated(-55, -36), seated(-114, 20.5), seated(-114, -20.5)
    crew = driver + front + rear_left + rear_right

    def at(target, y=None, z=120.0):
        """from ahead and above, through the frame, at a point in the cab"""
        through = np.array((6.0, target[1] if y is None else y, z))
        start = through + (through - np.array(target)) * 4
        return {'start': tuple(start), 'through': target}

    return [
        {'name': 'intact pane, level through the frame', 'start': (300, 0, 120), 'through': (0, 0, 120),
            'expect': 'stop 0', 'contacts': 1},
        {'name': 'lost pane, level through the frame and out over the back', 'start': (300, 0, 120),
            'through': (0, 0, 120), 'lost': pane, 'expect': 'pass', 'contacts': 1},
        {'name': 'lost pane, from behind over the back and out through the frame', 'start': (-400, 0, 120),
            'through': (0, 0, 120), 'lost': pane, 'expect': 'pass', 'contacts': 1},
        {'name': 'lost pane, the frame under it', 'start': (300, 0, 104.5), 'through': (0, 0, 104.5), 'lost': pane,
            'expect': 'stop 0', 'named': 'JeepArmyScreen', 'within': 12},
        {'name': 'lost pane, spare tyre top standing clear of every hull piece', 'start': (300, -25, 107),
            'through': (0, -25, 107), 'lost': pane, 'expect': 'stop 0', 'named': 'JeepArmySpare', 'contacts': 1},
        {'name': 'lost pane, empty front passenger seat', **at((-48, -36, 56)), 'lost': pane, 'expect': 'stop 1',
            'named': 'JeepArmySeat', 'within': 48},
        {'name': 'lost pane, empty rear seat', **at((-108, -20.5, 56)), 'lost': pane, 'expect': 'stop 1',
            'named': 'JeepArmy', 'within': 48},
        {'name': 'lost pane, tub floor', **at((-14, -6, 36)), 'lost': pane, 'expect': 'stop 1', 'named': 'JeepArmy',
            'within': 60},
        {'name': 'lost pane, bonnet from behind through the frame', 'start': (-60, 0, 150), 'through': (6, 0, 118),
            'lost': pane, 'expect': 'stop 1', 'named': 'JeepArmyBonnet', 'within': 12},
        {'name': 'lost pane, bonnet from above', 'start': (60, 0, 300), 'through': (60, 0, 0), 'lost': pane,
            'expect': 'stop 0', 'named': 'JeepArmyBonnet', 'within': 12},
        {'name': 'lost pane, rear panel from behind', 'start': (-400, 58, 70), 'through': (0, 58, 70), 'lost': pane,
            'expect': 'stop 0', 'named': 'JeepArmyBody', 'within': 12},
        {'name': 'lost pane, door gap below the tub rim', 'start': (-45, 300, 70), 'through': (-45, 0, 70),
            'lost': pane, 'expect': 'stop 0'},
        {'name': 'lost pane, across the cab above the tub rim', 'start': (-10, 300, 100), 'through': (-10, 0, 100),
            'lost': pane, 'expect': 'pass', 'contacts': 0},
        {'name': 'lost pane, seated driver past the wheel', **at(driver[0], y=-20), 'lost': pane, 'seated': crew,
            'expect': 'occupant'},
        {'name': 'lost pane, steering wheel before the seated driver', **at(driver[0]), 'lost': pane, 'seated': crew,
            'expect': 'stop 0', 'named': 'JeepArmySteering'},
        {'name': 'lost pane, seated front passenger', **at(front[0]), 'lost': pane, 'seated': crew,
            'expect': 'occupant'},
        {'name': 'lost pane, seated rear passenger over the front seats', **at(rear_right[1], z=124.0), 'lost': pane,
            'seated': crew, 'expect': 'occupant'},
        {'name': 'lost pane, front seat back before the seated rear passenger', **at(rear_right[0], y=-44),
            'lost': pane, 'seated': rear_right, 'expect': 'stop 0', 'named': 'JeepArmySeat'},
        {'name': 'intact pane, seated front passenger', **at(front[0]), 'seated': crew, 'expect': 'stop 0'},
        {'name': 'lost pane, between the seated crew and out', 'start': (300, 0, 120), 'through': (0, 0, 120),
            'lost': pane, 'seated': crew, 'expect': 'pass'},
    ]


def desoto_cases():
    left, right = 'DeSotoGlass_DoorFL', 'DeSotoGlass_DoorFR'
    across = {'start': (5, 300, 92), 'through': (5, 0, 92)}
    return [
        {'name': 'every pane whole, across the cab', **across, 'expect': 'stop 0', 'contacts': 1},
        {'name': 'near door pane lost, across the cab', **across, 'lost': (left,), 'expect': 'stop 0',
            'named': right, 'contacts': 1},
        {'name': 'both door panes lost, across the cab', **across, 'lost': (left, right), 'expect': 'pass',
            'contacts': 1},
        {'name': 'both door panes lost, down into the bench', 'start': (5, 300, 200), 'through': (5, 68, 92),
            'lost': (left, right), 'expect': 'stop 0', 'named': 'DeSoto'},
        {'name': 'both door panes lost, the door skin under the pane', 'start': (5, 300, 60), 'through': (5, 0, 60),
            'lost': (left, right), 'expect': 'stop 0', 'named': 'DeSoto', 'within': 24},
        {'name': 'far door pane lost, across the cab', **across, 'lost': (right,), 'expect': 'stop 0',
            'named': left, 'within': 24},
    ]


def check_wiring():
    cab = (ROOT / 'drivables/SealedCab.cpp').read_text()
    opening = squash(function(cab, 'static bool ThroughOpening('))
    for line in ('ShatteredGlassPanes(hull,panes,VehicleGlass::kPanelCapacity)',
            'floatfirst=HullShots::ContactDistance(hits,hull->refID,-1.0f,0);if(!(first<distance))first=distance;',
            'Survey(root,origin,ray,first-BonnetDamage::kShellReach,panes,paneCount)',
            'HullShots::ContactDistance(hits,hull->refID,fraction,seen.solid):INFINITY',
            'EntersOpening(first,seen.pane)&&OpeningPasses(distance,seen.solid,later)'):
        check(line in opening, f'ThroughOpening lost {line}')
    check('auto*root=paneCount?(NiAVObject*)GetVehicleNode(hull):nullptr;if(!root)returnfalse;' in opening,
        'a hull with every pane whole is surveyed')
    survey = squash(function(cab, 'static Opening Survey('))
    check('pick.observeCull=false;' in survey and 'hit->distance<from' in survey
        and 'Shown(hit->result,root)' in survey, 'the survey does not read hidden panes and shown shapes in one pick')
    contact = squash(function(cab, 'bool RayContact('))
    check('Actor*occupant=NearestOccupant(hull->refID,hits,fraction,bone,seat);' in contact
        and 'if(!occupant)returnoccupantOut||!ThroughOpening(projectile,hull,origin,contact,hits,fraction);' in contact,
        'RayContact does not ask every seat before the opening')
    seats = squash(function(cab, 'static Actor* NearestOccupant('))
    check('seat<=kPassengerCapacity' in seats and 'SeatOccupancy::At(vehicleID,seat):VehicleDriver(vehicleID)' in seats,
        'NearestOccupant does not cover the driver and every passenger seat')
    check(float(re.search(r'kShellReach\s*=\s*([0-9.]+)', (ROOT / 'drivables/BonnetDamage.h').read_text()).group(1))
        == REACH, 'shell reach moved')


def main():
    with tempfile.TemporaryDirectory(prefix='opening-shots-') as tmp:
        binary = build(tmp)
        run_cases(binary, 'jeep', Car('jeep_army/jeep_army_onebody.nif'), jeep_cases())
        run_cases(binary, 'desoto', Car('desoto/desoto_onebody.nif'), desoto_cases())
    check_wiring()
    for failure in failures:
        print('FAIL', failure)
    if failures:
        sys.exit(1)
    print('PASS opening shots: occupied seats, empty openings, shown body and whole panes on the jeep and the DeSoto')


if __name__ == '__main__':
    main()
