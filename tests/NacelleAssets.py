#!/usr/bin/env python3
"""verify native nacelle matrices against stored NIF bytes and aircraft forward."""
from pathlib import Path
import argparse
import io
import math
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from bsa_archive import BSAReader
from build_vertibird_gear import N, load, name, scene, rotation_xyz
import numpy as np

parser = argparse.ArgumentParser()
parser.add_argument('--source', type=Path, default=ROOT / 'drivables/Rotorcraft.cpp')
args = parser.parse_args()
publisher = args.source.read_text().split('static bool PresentNacelles(', 1)[1].split('\n\tvoid RestoreParkedNacelles', 1)[0]
argument = re.search(r'kAddr_MatrixFromEuler, &rotation, ([-]?)angles\[i\], 0.0f, 0.0f', publisher)
assert argument, 'unrecognised native matrix call; review the contract test'
sign = -1 if argument[1] else 1

def native_matrix(angle):
    #ida 0xa59540: raw nine-float output, not pyffi's displayed matrix rows
    c, s = math.cos(sign * angle), math.sin(sign * angle)
    return np.array([[1, 0, 0], [0, c, s], [0, -s, c]])

def stored_matrix(matrix, nif):
    stream = io.BytesIO()
    matrix.write(stream, nif)
    #ida 0xa59a30 loads nine floats consecutively into the native matrix
    return np.array(struct.unpack('<9f', stream.getvalue())).reshape(3, 3)

archive = BSAReader('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa')
donor = N.Data()
donor.read(io.BytesIO(archive.extract('meshes/vehicles/vertibirdencount01.nif')))
source = (ROOT / 'dynamics/NacelleDynamics.h').read_text()
value = lambda key: float(re.search(r'constexpr float ' + key + r' = (-?[\d.]+)f?;', source)[1])
seq = next(s for s in donor.roots[0].controller.controller_sequences if name(s) == 'Left')
tracks = {c.get_node_name().decode(): c for c in seq.controlled_blocks}
nodes = {name(n): n for n in scene(donor.roots[0])}
rig = load(ROOT / 'mod/meshes/drivables/vertibird/vertibird_onebody.nif')
rig_nodes = {name(n): n for n in scene(rig.roots[0])}
for key in ('LeftWing', 'RightWing', 'LeftProp', 'RightProp'):
    assert key in rig_nodes

for side in ('Left', 'Right'):
    expected = stored_matrix(nodes[side + 'Wing'].rotation, donor)
    actual = native_matrix(value('kCruise' + side))
    assert np.max(np.abs(actual - expected)) < 1e-6, side + ' cruise native bytes disagree with vanilla NIF storage'
    angles = [g.keys[0].value for g in tracks[side + 'Wing'].interpolator.data.xyz_rotations]
    parked = N.Matrix33()
    displayed = rotation_xyz(angles)
    for row in range(3):
        for column in range(3):
            setattr(parked, f'm_{row + 1}{column + 1}', displayed[row, column])
    assert np.max(np.abs(native_matrix(value('kParked' + side)) - stored_matrix(parked, donor))) < 1e-6, side + ' landed storage'
    #the rotor hub sits above the left hinge and below the mirrored right hinge
    shaft = np.array([0, 0, math.copysign(1, rig_nodes[side + 'Prop'].translation.z)])
    body = stored_matrix(rig_nodes['Body'].rotation, rig)
    payload = stored_matrix(rig_nodes['VertibirdBody'].rotation, rig)
    hover = body @ payload @ native_matrix(value('kHover' + side)) @ shaft
    assert abs(hover[0]) < 1e-6 and hover[2] > .999, side + ' hover shaft must point up'
    for pose in ('Parked', 'Cruise'):
        direction = body @ payload @ native_matrix(value('k' + pose + side)) @ shaft
        assert direction[0] > 0 and direction[2] > 0, side + ' shaft must tilt toward aircraft +X and remain above the wing'
    print(side + ': native bytes match vanilla; hover points up; parked/cruise tilt forward')

for seq in rig.roots[0].controller.controller_sequences:
    assert not any(c.get_node_name().decode() in ('LeftWing', 'RightWing') for c in seq.controlled_blocks), 'gear animation competes with nacelles'
print('Existing Drivables mesh supplies both wing pivots; gear clips do not own them')
