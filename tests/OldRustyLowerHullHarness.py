"""Check fitted collision, retained bodywork and unchanged rig/physical properties."""

import hashlib
import io
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from build_vehicle_onebody import load, body_summary
from fit_old_rusty_lower_hull import MODEL, DIRECTORY, lower_planes, exterior_points, fit
from validate_pedestrian_bonnet_collision import occupied

BASELINE = "6cf47b0f475b199d044eb0e9f5ac0d1a91a12c43"


def baseline(path, revision=BASELINE):
    model = N.Data()
    model.read(io.BytesIO(subprocess.check_output(["git", "show", revision + ":" + path.relative_to(ROOT).as_posix()], cwd=ROOT)))
    return model


def visual(model):
    result = []
    for node in model.roots[0].tree():
        if isinstance(node, N.NiAVObject):
            row = [type(node).__name__, node.name, node.flags, node.get_transform().get_hash()]
            if isinstance(node, N.NiGeometry):
                row += [node.data.get_hash(), [p.get_hash() for p in node.properties],
                        node.skin_instance.get_hash() if node.skin_instance else None]
            result.append(row)
    return result


model = load(MODEL)
planes = lower_planes(model.roots[0])
points = exterior_points(model.roots[0])
assert np.max(points @ planes[:, :3].T + planes[:, 3]) < 0
for path in (MODEL, DIRECTORY / "old_rusty_car_physproxy.nif"):
    old, new = baseline(path), load(path)
    a, b = old.roots[0].collision_object.body, new.roots[0].collision_object.body
    assert visual(baseline(path, "373fcc55c")) == visual(new), "render geometry, rig, wheel datum or attachments moved"
    props_a, props_b = body_summary(a), body_summary(b)
    props_a.pop("hull"); props_b.pop("hull")
    assert props_a == props_b, "mass, COM, inertia or body settings changed"
    assert b.shape.num_sub_shapes <= 5
    for after in b.shape.sub_shapes:
        assert a.shape.sub_shapes[0].radius == after.radius
        assert a.shape.sub_shapes[0].material.material == after.material.material
        vertices = np.array([v.as_list()[:3] for v in after.vertices]) * 7
        equations = np.array([[n.x, n.y, n.z, n.w * 7] for n in after.normals])
        assert np.max(vertices @ equations[:, :3].T + equations[:, 3]) < .001
        assert any(occupied([before], vertices).all() for before in a.shape.sub_shapes), "collision expanded"
        assert len(vertices) <= 64
    if path == MODEL:
        covered = occupied(list(a.shape.sub_shapes), points) & (points[:, 2] >= 26.4)
        assert covered.any() and occupied(list(b.shape.sub_shapes), points[covered]).all(), "previously collidable bodywork lost"
        probes = np.array([[174.0, -79.5, 21.5], [-202.0, 79.5, 21.5]])
        assert occupied(list(a.shape.sub_shapes), probes).all()
        assert not occupied(list(b.shape.sub_shapes), probes).any(), "logged phantom corners remain"
    assert not fit(new, planes)[0], "repeated authoring changed hull"
    print("PASS", path.name, "retained geometry/properties, contained hull, <=64 vertices, repeat fit")

raw = MODEL.read_bytes()
sidecars = ROOT / "mod/meshes/drivables/effects/carcrush"
for suffix in ("ccollision", "ccrush"):
    blob = (sidecars / ("drv_old_rusty_car_onebody." + suffix)).read_bytes()
    assert blob[140:172] == hashlib.sha256(raw).digest(), suffix + " digest stale"
print("PASS logged false-contact corners removed; bodywork above 26.4 retained; damage sidecars match")
