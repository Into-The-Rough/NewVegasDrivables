"""Build dormant movable collision from the tank's collision sidecars."""
import os
import sys
if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

from pathlib import Path
import struct
import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_phys_proxy import convex_shape

ROOT = Path(__file__).resolve().parents[1]
FOLDER = ROOT / 'mod/meshes/drivables/effects/carcrush'


def read(path):
    data = path.read_bytes()
    magic, version, count, model, digest = struct.unpack_from('<4sII128s32s', data)
    assert magic == b'CCOL' and version == 1 and 0 < count <= 64
    offset = 172
    bodies = []
    for _ in range(count):
        depth, *fields = struct.unpack_from('<I16HIII', data, offset)
        indices, nv, nt, ns = fields[:16], *fields[16:]
        offset += 48
        assert depth <= 16 and 4 <= nv <= 8192 and 0 < nt <= 16384 and 0 < ns <= 128
        vertices = np.frombuffer(data, '<f4', nv * 3, offset).reshape(nv, 3).astype(float)
        offset += nv * 12 + nt * 8
        subshapes = np.frombuffer(data, '<u4', ns * 3, offset).reshape(ns, 3)
        offset += ns * 12
        assert np.isfinite(vertices).all() and subshapes[:, 1].sum() == nv
        bodies.append((tuple(indices[:depth]), vertices, int(subshapes[0, 2])))
    assert offset == len(data)
    return model.split(b'\0')[0].decode(), digest.hex(), bodies


def build(path):
    model, digest, bodies = read(path)
    nif = N.Data(version=0x14020007, user_version=11, user_version_2=34)
    nif.header.endian_type = 1
    root = N.BSFadeNode()
    root.name = ('DrvLoad_' + digest).encode()
    root.flags = 0xE
    flags = N.BSXFlags(); flags.name = b'BSX'; flags.integer_data = 2
    root.add_extra_data(flags)
    for index, (_, vertices, material) in enumerate(bodies):
        node = N.NiNode(); node.name = f'DrvLoadBody{index:02d}'.encode(); node.flags = 0x1E
        root.add_child(node)
        #sidecar points are already havok units; the shared convex author expects game units
        shape, _, _ = convex_shape(vertices * 7, material)
        shape.radius = .02
        body = N.bhkRigidBody(); body.shape = shape
        body.havok_col_filter.layer = body.havok_col_filter_copy.layer = 4
        body.motion_system = 4; body.quality_type = 4
        body.friction = .8; body.restitution = .02
        body.linear_damping = .1; body.angular_damping = .2
        body.max_linear_velocity = 30; body.max_angular_velocity = 3
        body.penetration_depth = .05
        low, high = vertices.min(0), vertices.max(0)
        extent, center = high - low, (high + low) / 2
        #100 kg per cubic metre approximates hollow vehicle shells; inertia stays about the native origin
        mass = float(np.clip(np.prod(extent / 10) * 100, 80, 12000))
        body.mass = mass
        inertia = mass * ((np.dot(extent, extent) - extent * extent) / 12
                          + np.dot(center, center) - center * center)
        body.inertia.m_11, body.inertia.m_22, body.inertia.m_33 = map(float, np.maximum(inertia, .1))
        collision = N.bhkCollisionObject(); collision.target = node; collision.body = body; collision.flags = 1
        node.collision_object = collision
    nif.roots = [root]
    output = path.with_suffix('.load.nif')
    with output.open('wb') as stream:
        nif.write(stream)
    return len(bodies), output.stat().st_size


if __name__ == '__main__':
    paths = [Path(x) for x in sys.argv[1:]] or sorted(FOLDER.glob('*.ccollision'))
    totals = [build(path) for path in paths]
    print(f'loader loads: {len(paths)} models, {sum(x[0] for x in totals)} bodies, {sum(x[1] for x in totals)} bytes')
