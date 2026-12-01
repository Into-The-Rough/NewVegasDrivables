"""Check the Formula Racer's nose collision fit against the box it replaced."""

import io
import subprocess
import sys
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from build_vehicle_onebody import load, body_summary
from fit_formula_nose_collision import MARGIN, MODELS, PIVOT_X, RADIUS, body_points, fit, nose_planes
from fit_pedestrian_bonnet_collision import render_contract
from validate_pedestrian_bonnet_collision import occupied

BEFORE = "c081822b7"

source = load(MODELS[0])
planes = nose_planes(source.roots[0], min(v.z for v in source.roots[0].collision_object.body.shape.vertices) * 7 - RADIUS)
points = body_points(source.roots[0])
nose = points[points[:, 0] > PIVOT_X]
grid = np.array(np.meshgrid(np.linspace(-150, 136, 144), np.linspace(-66, 66, 23), np.linspace(0, 100, 51),
	indexing="ij")).reshape(3, -1).T

for path in MODELS:
	old = N.Data()
	old.read(io.BytesIO(subprocess.check_output(["git", "show", BEFORE + ":" + path.relative_to(ROOT).as_posix()], cwd=ROOT)))
	new = load(path)
	a, b = old.roots[0].collision_object.body, new.roots[0].collision_object.body
	assert isinstance(b.shape, N.bhkConvexVerticesShape) and b.shape.num_vertices <= 64
	assert b.shape.radius == a.shape.radius and b.shape.material.material == a.shape.material.material
	before, after = body_summary(a), body_summary(b)
	before.pop("hull")
	after.pop("hull")
	assert before == after, "body properties changed"
	assert render_contract(old) == render_contract(new), "drawn meshes changed"
	inside_old, inside_new = occupied([a.shape], grid), occupied([b.shape], grid)
	assert not (inside_new & ~inside_old).any(), "collision grew"
	behind = grid[:, 0] <= PIVOT_X
	assert np.array_equal(inside_old[behind], inside_new[behind]), "collision behind the front axle changed"
	removed = int((inside_old & ~inside_new).sum())
	assert removed > 0
	#every drawn nose point stays MARGIN above every cut, so the collision surface sits MARGIN plus the radius under it
	shifted = nose - np.array([0.0, 0.0, MARGIN])
	assert (shifted @ planes[:, :3].T + planes[:, 3]).max() <= 1e-3, "drawn underside below a cut"
	probe = np.array([[131.0, 0.0, 14.0], [131.0, 40.0, 14.0], [120.0, -40.0, 13.0]])
	assert occupied([a.shape], probe).all() and not occupied([b.shape], probe).any(), "nose void kept"
	assert not fit(new, planes)[0], "repeat fit changed serialized collision"
	assert fit(old, planes)[0], "fresh baseline did not change"
	print(f"PASS {path.name}: {b.shape.num_vertices} vertices, {removed} of {int(inside_old.sum())} grid points removed "
		"ahead of the axle, behind unchanged, body and meshes unchanged, repeatable fit")
