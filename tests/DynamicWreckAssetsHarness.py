import io
import subprocess
import sys

import numpy as np
from pyffi.formats.nif import NifFormat

sys.path.insert(0, "tools")
from build_dynamic_wrecks import MARKER, SLICES, VEHICLES, clipped_points, load, paths, triangles
from wreck_asset_contract import valid_hulk_collision


for vehicle in VEHICLES:
    live_path, wreck_path = paths(vehicle)
    root = load(wreck_path).roots[0]
    original = NifFormat.Data()
    original.read(io.BytesIO(subprocess.check_output([
        "git", "show", "HEAD:" + str(wreck_path.relative_to(wreck_path.parents[4]))])))
    baseline = original.roots[0]
    assert [n.get_hash() for n in root.children] == [n.get_hash() for n in baseline.children]
    assert root.translation.as_tuple() == baseline.translation.as_tuple()
    assert root.rotation.as_tuple() == baseline.rotation.as_tuple()
    assert root.scale == baseline.scale == 1
    assert root.name == MARKER
    assert root.collision_object.target is root
    assert root.collision_object.flags == 13
    bsx = next(x.integer_data for x in root.extra_data_list if isinstance(x, NifFormat.BSXFlags))
    assert bsx & (2 | 64 | 256) == (2 | 64 | 256)
    body = root.collision_object.body
    assert valid_hulk_collision([root.collision_object], [body], [])
    assert valid_hulk_collision([baseline.collision_object], [baseline.collision_object.body],
        [b for b in original.get_global_iterator() if isinstance(b, NifFormat.bhkBoxShape)])
    assert body.motion_system == 3 and body.quality_type == 5
    assert body.mass == load(live_path).roots[0].collision_object.body.mass > 0
    assert body.havok_col_filter.layer == body.havok_col_filter_copy.layer == 4
    assert body.havok_col_filter.flags_and_part_number == 0
    assert body.translation.as_tuple() == (0, 0, 0, 0)
    assert (body.rotation.x, body.rotation.y, body.rotation.z, body.rotation.w) == (0, 0, 0, 1)
    inertia = np.array([[getattr(body.inertia, f"m_{r+1}{c+1}") for c in range(3)] for r in range(3)])
    assert np.isfinite(inertia).all() and np.linalg.eigvalsh(inertia).min() > 0
    assert np.allclose(inertia, inertia.T)
    mesh = triangles(root)
    cuts = np.linspace(mesh[:, :, 0].min(), mesh[:, :, 0].max(), SLICES + 1)
    assert body.shape.num_sub_shapes == SLICES
    for a, b, shape in zip(cuts, cuts[1:], body.shape.sub_shapes):
        points = clipped_points(mesh, a, b)
        vertices = np.array([(v.x, v.y, v.z) for v in shape.vertices])
        planes = np.array([(p.x, p.y, p.z, p.w) for p in shape.normals])
        assert 4 <= len(vertices) <= 64 and np.isfinite(vertices).all()
        assert np.allclose(np.linalg.norm(planes[:, :3], axis=1), 1)
        assert np.max(vertices @ planes[:, :3].T + planes[:, 3]) < 1e-4
        #all triangle fragments, including cut edges, lie inside the serialized collision
        assert np.max(points @ planes[:, :3].T + planes[:, 3]) < 1e-4
    print(vehicle, "visual unchanged, convex coverage and dynamic body contract passed", flush=True)

source = open("Drivables.cpp", encoding="utf-8").read()
start = source.index('Log("vehicle destroyed, ejecting")')
end = source.index("\n\t\t}", start)
death = source[start:end]
assert death.index("WreckPhysics::Capture") < death.index("StopDriving") < death.index("SwapHulkWithMotion")
assert "WreckPhysics::Update(dt);" in source and "WreckPhysics::Reset();" in source
print("occupied destruction captures before parking and registers pump/reset")
