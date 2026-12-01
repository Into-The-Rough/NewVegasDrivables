"""Pitch-plane replay of a tracked hull driven at a bank, its springs, travel stop and solver from production, its hull the shipped driving hull.

With no arguments it replays every tracked profile in turn. --profile VehicleNN replays one, and passes the rest of the
arguments to it. A compound driving hull's side outline is the convex outline of all its pieces."""
import os
import sys

if os.environ.get("PYTHONHASHSEED") != "0":
    env = os.environ.copy()
    env["PYTHONHASHSEED"] = "0"
    os.execve(sys.executable, [sys.executable] + sys.argv, env)

from pathlib import Path
import subprocess
import tempfile

import numpy as np
from pyffi.formats.nif import NifFormat
from scipy.spatial import ConvexHull

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'tools'))
import build_phys_proxy as proxy

VEHICLES = {
    'Vehicle39': ('pershing', 'pershing/pershing_onebody.nif'),
    'Vehicle41': ('fo4-tank', 'fo4-tank/fo4_tank_onebody.nif'),
    'Vehicle42': ('marine-apc', 'marine-apc/marine_apc_onebody.nif'),
    'Vehicle50': ('bucket_loader', 'bucket_loader/bucket_loader_onebody.nif'),
}


def shipped_body(nif):
    """the driving hull, the heaviest rigid body"""
    data = NifFormat.Data()
    with open(nif, 'rb') as stream:
        data.read(stream)
    bodies = [block for block in data.blocks if type(block).__name__.startswith('bhkRigidBody')
              and type(block.shape).__name__ in ('bhkConvexVerticesShape', 'bhkListShape')]
    if not bodies:
        sys.exit('%s: no convex or compound hull body' % nif.name)
    return max(bodies, key=lambda body: body.mass)


def hull_vertices(shape):
    if type(shape).__name__ == 'bhkListShape':
        return [v for sub in shape.sub_shapes for v in hull_vertices(sub)]
    if type(shape).__name__ != 'bhkConvexVerticesShape':
        sys.exit('unexpected hull piece %s' % type(shape).__name__)
    return [[v.x, v.y, v.z] for v in shape.vertices]


def nif_nodes(path):
    """node name to root-frame translation, as tests/TrackBeltHarness.py reads it"""
    data = NifFormat.Data()
    with open(path, 'rb') as stream:
        data.read(stream)
    nodes = {}

    def walk(node, rotation, translation, scale):
        r = node.rotation
        local = np.array([[r.m_11, r.m_21, r.m_31], [r.m_12, r.m_22, r.m_32], [r.m_13, r.m_23, r.m_33]])
        translation = translation + scale * rotation @ np.array([node.translation.x, node.translation.y, node.translation.z])
        rotation, scale = rotation @ local, scale * node.scale
        if isinstance(node, NifFormat.NiNode):
            name = node.name.decode() if isinstance(node.name, bytes) else str(node.name)
            nodes.setdefault(name, translation)
            for child in node.children:
                if child is not None and isinstance(child, NifFormat.NiAVObject):
                    walk(child, rotation, translation, scale)

    for block in data.roots:
        if isinstance(block, NifFormat.NiNode):
            walk(block, np.eye(3), np.zeros(3), 1.0)
    return nodes


def side_outline(points):
    xz = np.asarray(points)[:, [0, 2]]
    return xz[ConvexHull(xz).vertices]


def header(section):
    target, path = VEHICLES[section]
    nif = root / 'mod' / 'meshes' / 'drivables' / path
    body = shipped_body(nif)
    units = proxy.UNITS_PER_HAVOK
    shipped = np.array(hull_vertices(body.shape)) * units
    outline = side_outline(shipped)
    if type(body.shape).__name__ == 'bhkConvexVerticesShape':
        clip = float(shipped[:, 2].min())
        points, _ = proxy.track_floor_points(proxy.report_points(target), clip, proxy.belt_run(target))
        reference, outline = outline, side_outline(points)
        if len(outline) != len(reference) or max(np.abs(reference - p).sum(axis=1).min() for p in outline) > 0.1:
            sys.exit('the proxy tool outline of %s no longer matches %s' % (target, nif.name))
    #havok units are a tenth of a metre, so inertia in kg m^2 is a hundredth
    lines = ['#pragma once', '', 'namespace TrackBeltHull', '{',
              '\tconstexpr float kMass = %.3ff;' % body.mass,
              '\tconstexpr float kComX = %.4ff;' % (body.center.x * units),
              '\tconstexpr float kComZ = %.4ff;' % (body.center.z * units),
              '\tconstexpr float kPitchInertia = %.1ff;' % (body.inertia.m_22 * 0.01),
              '\tconstexpr int kCount = %d;' % len(outline),
              '\tconstexpr float kOutline[kCount][2] = {']
    lines += ['\t\t{%.4ff, %.4ff},' % (x, z) for x, z in outline]
    lines += ['\t};', '}', '']
    nodes = nif_nodes(nif)
    links = [nodes['TrkL%02d' % i] for i in range(len(nodes)) if 'TrkL%02d' % i in nodes]
    lines += ['namespace TrackBeltLinks', '{',
               '\tconstexpr unsigned kCount = %d;' % len(links),
               '\tconstexpr float kLinks[kCount][3] = {']
    lines += ['\t\t{%.4ff, %.4ff, %.4ff},' % tuple(p) for p in links]
    lines += ['\t};', '\t//WheelFL, WheelFR, WheelRL, WheelRR empty heights in the root frame',
               '\tconstexpr float kSupportZ[4] = {%s};' % ', '.join('%.4ff' % nodes[w][2] for w in ('WheelFL', 'WheelFR', 'WheelRL', 'WheelRR')),
               '}', '']
    return '\n'.join(lines)


def replay(section, args):
    with tempfile.TemporaryDirectory(prefix='track-belt-replay-') as folder:
        (Path(folder) / 'TrackBeltHull.h').write_text(header(section))
        exe = Path(folder) / 'track-belt-replay'
        subprocess.run(['g++', '-std=c++17', '-O2', '-I', str(root), '-I', folder, '-include', 'tests/msvc_compat.h',
                        'tests/TrackBeltReplayHarness.cpp', 'drivables/ProfileConfig.cpp', 'drivables/ConfigKeys.cpp',
                        '-o', str(exe)], cwd=root, check=True)
        return subprocess.run([str(exe), '--profile', section] + args, cwd=root).returncode


args = sys.argv[1:]
if args[:1] == ['--profile']:
    if len(args) < 2 or args[1] not in VEHICLES:
        sys.exit('--profile takes one of %s' % ', '.join(VEHICLES))
    sys.exit(replay(args[1], args[2:]))
sys.exit(max(replay(section, args) for section in VEHICLES))
