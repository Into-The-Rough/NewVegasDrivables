"""Check the finished hulls and reproduce them from the original sedan fits."""

import hashlib
import io
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from build_vehicle_onebody import body_summary, load
from car_crush_collision import bake
from fit_sedan_clearance import fit
from pyffi.formats.nif import NifFormat as N


def check(path, front, rear):
	raw = subprocess.check_output(["git", "show", "7f0c4f8a7:" + path.relative_to(ROOT).as_posix()], cwd=ROOT)
	model = N.Data()
	model.read(io.BytesIO(raw))
	body = model.roots[0].collision_object.body
	original = list(body.shape.sub_shapes)
	before = body_summary(body)
	assert fit(model, path.parent.name)
	assert not fit(model, path.parent.name)
	actual = load(path)
	current = actual.roots[0].collision_object.body
	after = body_summary(current)
	before.pop("hull")
	points = np.array(after.pop("hull")) * 7
	assert before == after, "rigid body properties changed"
	ends = [points[points[:, 0] * direction > 0.01, 2].min() for direction in (1, -1)]
	assert np.allclose(ends, (front, rear), atol=.0001), (path, ends)
	for old, expected, new in zip(original, body.shape.sub_shapes, current.shape.sub_shapes, strict=True):
		assert old.radius == new.radius and old.material.material == new.material.material
		assert 4 <= new.num_vertices <= 64
		vertices = np.array([v.as_list() for v in new.vertices])
		planes = np.array([p.as_list() for p in new.normals])
		assert np.array_equal(vertices, [v.as_list() for v in expected.vertices])
		assert np.array_equal(planes, [p.as_list() for p in expected.normals])
		assert np.allclose(np.linalg.norm(planes[:, :3], axis=1), 1, atol=1e-5)
		distances = vertices[:, :3] @ planes[:, :3].T + planes[:, 3]
		assert np.abs(distances.max(axis=0)).max() < .0001, "stale face planes"
		assert np.abs(distances.max(axis=1)).max() < .0001, "unsupported vertex"
		bounds = np.array([p.as_list() for p in old.normals])
		assert (vertices[:, :3] @ bounds[:, :3].T + bounds[:, 3]).max() < .0001, "expanded hull"
	if path.stem.endswith("_onebody"):
		digest = hashlib.sha256(path.read_bytes()).digest()
		base = ROOT / "mod/meshes/drivables/effects/carcrush" / ("drv_" + path.stem)
		key = str(path.relative_to(ROOT / "mod")).replace("/", "\\")
		assert base.with_suffix(".ccollision").read_bytes() == bake(actual, key, digest)
		assert base.with_suffix(".ccrush").read_bytes()[140:172] == digest
		assert load(base.with_suffix(".load.nif")).roots[0].name == ("DrvLoad_" + digest.hex()).encode()
	print(f"PASS {path.name} front {front} rear {rear}")


for vehicle, front, rear in (("highwayman", 27, 30), ("desoto", 27.3, 28.2),
		("corvega", 25.9, 26), ("old_rusty_car", 26.4, 26.4)):
	for suffix in ("onebody", "physproxy"):
		check(ROOT / "mod/meshes/drivables" / vehicle / f"{vehicle}_{suffix}.nif", front, rear)
