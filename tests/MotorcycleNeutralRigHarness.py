"""Compare neutral motorcycle rigs with their former authored coordinate frames."""
import argparse
import io
import json
import os
from pathlib import Path
import subprocess
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable, *sys.argv], dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from normalize_motorcycle_rig import normalize, IDENTITY
from build_vertibird_onebody import load, find
from build_motorcycle_instruments import calibration

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--before', type=Path)
parser.add_argument('--report', type=Path)
args = parser.parse_args()
CONTROL_NAMES = {b'Bip01', b'Base', b'RotControl'}


def dump(data):
    stream = io.BytesIO()
    data.write(stream)
    return stream.getvalue()


def scene(root):
    result = {}

    def walk(node, path, parent):
        if not isinstance(node, N.NiAVObject):
            return
        world = parent @ np.array(node.get_transform().as_list()).T
        result[path] = node, world
        for index, child in enumerate(getattr(node, 'children', [])):
            if child:
                walk(child, path + (index,), world)

    walk(root, (), np.eye(4))
    return result


def compare(old, current):
    before, after = scene(old.roots[0]), scene(current.roots[0])
    assert before.keys() == after.keys(), 'hierarchy changed'
    position_error = normal_error = 0
    vertices = 0
    for path, (a, previous) in before.items():
        b, world = after[path]
        assert a.name == b.name and a.scale == b.scale
        if a.name in CONTROL_NAMES:
            continue
        assert np.allclose(previous, world, atol=2e-5, rtol=0), (a.name, 'frame moved')
        if isinstance(a, N.NiTriBasedGeom):
            va, na = a.get_skin_deformation() if a.skin_instance else (a.data.vertices, a.data.normals)
            vb, nb = b.get_skin_deformation() if b.skin_instance else (b.data.vertices, b.data.normals)
            pa = np.array([v.as_list() for v in va]) @ previous[:3, :3].T + previous[:3, 3]
            pb = np.array([v.as_list() for v in vb]) @ world[:3, :3].T + world[:3, 3]
            if len(pa):
                position_error = max(position_error, float(np.linalg.norm(pa - pb, axis=1).max()))
                vertices += len(pa)
            if len(na):
                normal_a = np.array([v.as_list() for v in na]) @ previous[:3, :3].T
                normal_b = np.array([v.as_list() for v in nb]) @ world[:3, :3].T
                normal_error = max(normal_error, float(np.linalg.norm(normal_a - normal_b, axis=1).max()))
    assert position_error < .001 and normal_error < .00001, (position_error, normal_error)
    return dict(nodes=len(before), vertices=vertices, max_vertex_error=position_error, max_normal_error=normal_error)


reports = {}
for name in ('motorcycle', 'shuriken', 'scrambler'):
    for suffix in ('onebody',) if name == 'motorcycle' else ('onebody', 'hulk'):
        rel = Path(f'mod/meshes/drivables/{name}/{name}_{suffix}.nif')
        data = load(ROOT / rel)
        old = N.Data()
        raw = (args.before / rel).read_bytes() if args.before else subprocess.check_output(
            ['git', 'show', '91f8905f6:' + rel.as_posix()], cwd=ROOT)
        old.read(io.BytesIO(raw))
        original_bytes = dump(old)
        original = scene(old.roots[0])
        saved = [(node, node.rotation.get_copy(), node.translation.get_copy()) for node, _ in original.values()]
        assert normalize(old.roots[0]), 'fixture must exercise the legacy rotations'
        for key in CONTROL_NAMES:
            assert find(old.roots[0], key.decode()).rotation.as_list() == IDENTITY
        generated_bytes = dump(old)
        assert generated_bytes == dump(data), f'{rel}: generated output differs'
        assert generated_bytes == (ROOT / rel).read_bytes(), 'serialization changed'
        assert not normalize(old.roots[0]) and dump(old) == generated_bytes, 'not idempotent'
        for node, rotation, translation in saved:
            node.rotation, node.translation = rotation, translation
        assert dump(old) == original_bytes, 'fields outside node transforms changed'
        reports[str(rel)] = compare(old, data)
        if name == 'motorcycle':
            a, b = calibration(old.roots[0]), calibration(data.roots[0])
            assert a.keys() == b.keys()
            for key in a:
                assert np.allclose(a[key], b[key], atol=.00001, rtol=0), (key, 'gauge calibration changed')
        root = data.roots[0]
        for key in CONTROL_NAMES:
            assert find(root, key.decode()).rotation.as_list() == IDENTITY
        steer_a, steer_b = find(old.roots[0], 'SteerFL'), find(root, 'SteerFL')
        rest_a, rest_b = steer_a.rotation.get_copy(), steer_b.rotation.get_copy()
        for angle in (-.6, 0, .6):
            rotation = N.Matrix33()
            c, s = float(np.cos(angle)), float(np.sin(angle))
            rotation.m_11, rotation.m_12, rotation.m_13 = c, s, 0
            rotation.m_21, rotation.m_22, rotation.m_23 = -s, c, 0
            rotation.m_31, rotation.m_32, rotation.m_33 = 0, 0, 1
            steer_a.rotation, steer_b.rotation = rest_a * rotation, rest_b * rotation
            compare(old, data)
        print(name, suffix, reports[str(rel)], 'steering and full scene preserved', flush=True)

root = N.NiNode()
nodes = [N.NiNode() for _ in range(4)]
for parent, child, name in zip([root] + nodes, nodes, ('Bip01', 'Base', 'RotControl', 'Body')):
    child.name = name.encode()
    child.rotation.set_identity()
    child.scale = 1
    parent.add_child(child)
nodes[0].rotation.m_11 = nodes[0].rotation.m_22 = -1
before = [n.rotation.as_list() for n in nodes]
nodes[2].controller = N.NiTransformController()
try:
    normalize(root)
    raise RuntimeError('animated frame accepted')
except AssertionError:
    assert [n.rotation.as_list() for n in nodes] == before, 'partial mutation before rejection'

if args.report:
    args.report.write_text(json.dumps(reports, indent=2) + '\n')
print('PASS neutral controls, deterministic regeneration, untouched mesh/skin/physics fields, gauges and steering')
