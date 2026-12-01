"""Check loader motion templates against every tank collision sidecar."""
from pathlib import Path
import struct
import numpy as np
from pyffi.formats.nif import NifFormat as N

root = Path(__file__).resolve().parents[1]
folder = root / 'mod/meshes/drivables/effects/carcrush'
sources = sorted(folder.glob('*.ccollision'))
assert sources and {p.stem for p in sources} == {p.name[:-9] for p in folder.glob('*.load.nif')}
total = 0
for path in sources:
    raw = path.read_bytes()
    magic, version, count, _, digest = struct.unpack_from('<4sII128s32s', raw)
    assert magic == b'CCOL' and version == 1
    nif = N.Data()
    with path.with_suffix('.load.nif').open('rb') as stream:
        nif.read(stream)
    assert len(nif.roots) == 1
    node = nif.roots[0]
    assert node.name == ('DrvLoad_' + digest.hex()).encode()
    assert len(node.children) == count and not node.collision_object
    offset = 172
    for i, child in enumerate(node.children):
        header = struct.unpack_from('<I16HIII', raw, offset)
        nv, nt, ns = header[-3:]
        offset += 48
        points = np.frombuffer(raw, '<f4', nv * 3, offset).reshape(nv, 3)
        offset += nv * 12 + nt * 8 + ns * 12
        assert child.name == f'DrvLoadBody{i:02d}'.encode()
        collision = child.collision_object
        assert collision and collision.target is child
        body = collision.body
        assert isinstance(body, N.bhkRigidBody) and body.motion_system == 4
        assert 80 <= body.mass <= 12000 and body.quality_type == 4
        assert all(abs(v) < 1e-6 for v in body.center.as_list())
        assert min(body.inertia.m_11, body.inertia.m_22, body.inertia.m_33) > 0
        assert body.havok_col_filter.layer == body.havok_col_filter_copy.layer == 4
        shape = body.shape
        assert isinstance(shape, N.bhkConvexVerticesShape) and shape.num_vertices >= 4
        planes = np.asarray([p.as_list() for p in shape.normals])
        vertices = np.asarray([p.as_list()[:3] for p in shape.vertices])
        assert np.isfinite(vertices).all() and np.isfinite(planes).all()
        assert np.allclose(np.linalg.norm(planes[:, :3], axis=1), 1, atol=1e-4)
        assert (points @ planes[:, :3].T + planes[:, 3]).max() < .005
        assert (vertices @ planes[:, :3].T + planes[:, 3]).max() < .005
        assert np.allclose(vertices.min(0), points.min(0), atol=.005)
        assert np.allclose(vertices.max(0), points.max(0), atol=.005)
        total += 1
    assert offset == len(raw)
print(f'PASS: same {len(sources)} tank models, {total} body paths, source digests, native dormant motion, positive inertia and fitted convex bounds')
