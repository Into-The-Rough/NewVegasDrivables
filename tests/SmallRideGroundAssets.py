#!/usr/bin/env python3
import configparser
import hashlib
import io
import json
import os
from pathlib import Path
import subprocess
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable, *sys.argv], dict(os.environ, PYTHONHASHSEED='0'))
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from build_vehicle_onebody import load, hull_points, world_map
from build_special_onebody import SPECS
from pyffi.formats.nif import NifFormat

config = configparser.ConfigParser(strict=False)
config.read(ROOT / 'config/NewVegasDrivables.ini')
assets = ROOT / 'mod/meshes/drivables'
manifest = json.loads((assets / 'effects/carcrush/manifest.json').read_text())

for name, mass, floor in [('unicycle',25,18), ('wheelchair',120,12.8)]:
    path = assets / name / (name + '_onebody.nif')
    nif = load(path)
    root = nif.roots[0]
    body = root.collision_object.body
    points = [[v * 7 for v in p] for p in hull_points(body)]
    assert abs(body.mass - mass) < .001
    assert abs(min(p[2] for p in points) - floor) < .001
    assert all(p[2] > 12 for p in points), 'hull must clear a 12-unit lip below the frame'
    assert body.havok_col_filter.layer == 35
    assert SPECS[name]['bounds'][2] == floor
    digest = hashlib.sha256(path.read_bytes()).digest()
    entries = [e for e in manifest if e['model'].replace('\\','/').endswith(name + '_onebody.nif')]
    assert len(entries) == 1 and entries[0]['sha256'] == digest.hex()
    for suffix in ['.ccrush','.ccollision']:
        sidecar = assets / 'effects/carcrush' / ('drv_' + name + '_onebody' + suffix)
        assert digest in sidecar.read_bytes()[:256]
    # compare the complete serialized visual tree with the committed source
    before = subprocess.check_output(['git','show','HEAD:' + path.relative_to(ROOT).as_posix()],cwd=ROOT)
    old = NifFormat.Data()
    old.read(io.BytesIO(before))
    def visual(data):
        data.roots[0].collision_object = None
        out = io.BytesIO()
        data.write(out)
        return out.getvalue()
    assert visual(nif) == visual(old), name + ' visual geometry or rig changed'

chair = load(assets / 'wheelchair/wheelchair_onebody.nif').roots[0]
world = world_map(chair)
nodes = {n.name.decode():n for n in chair.tree() if getattr(n,'name',b'')}
front = sum(world[id(nodes[n])][1][0] for n in ['WheelFL','WheelFR']) / 2
rear = sum(world[id(nodes[n])][1][0] for n in ['WheelRL','WheelRR']) / 2
profile = config['Vehicle12']
assert abs(profile.getfloat('fDynamicsFrontDistance') - front) < .001
assert abs(profile.getfloat('fDynamicsRearDistance') + rear) < .001
assert abs(profile.getfloat('fProbeFrontPosX') - front) < .001
assert abs(profile.getfloat('fProbeRearPosX') - rear) < .001
assert nodes['WheelFL'].translation.z < 0 and world[id(nodes['WheelFL'])][1][2] > 8
bike = load(assets / 'bicycle/bicycle_onebody.nif').roots[0]
base = next(n for n in bike.tree() if getattr(n,'name',b'') == b'Base')
assert abs(base.translation.z) < .001 and config['Vehicle3'].getfloat('fBaseRest') == 0
for section in ['Vehicle3','Vehicle8','Vehicle12']:
    assert config[section].getint('bFuel') == 0
    assert config[section].getint('bOneBody') == 1
# the hopper rider's hands and feet solve to sockets on the shipped model and its rig
for model in ['hopper/hopper_onebody.nif', 'hopper/skeleton.nif']:
    frame = next(n for n in load(assets / model).roots[0].tree() if getattr(n,'name',b'') == b'RotControl')
    held = {c.name.decode() for c in frame.children if c is not None and c.name}
    assert {'DrvGripL','DrvGripR','DrvFootrestL','DrvFootrestR'} <= held, model + ' lost its rider sockets, rerun tools/add_hopper_rider_sockets.py'
print('PASS small rides: collision floors, mass/filter, unchanged complete visual trees, matching crush assets, actual wheelchair axles, bicycle authored Base height, hopper rider sockets')
