#!/usr/bin/env python3
"""Rewrite the driven collision hull of a built tracked vehicle with the floor its tracks roll over.

The asset chains start in Blender; this applies the proxy tool's --track-floor shape to
the shipped NIFs without rebuilding them, from the same build report and belly height.

	python3 tools/reshape_tracked_hull.py pershing 24 pershing_physproxy.nif pershing_onebody.nif
"""

import argparse
import os
import sys

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

import numpy as np
from pyffi.formats.nif import NifFormat

import build_phys_proxy as physics


def floor_span(points, floor):
	low = points[points[:, 2] <= floor(points[:, 0]) + 0.05]
	flat = low[low[:, 2] <= points[:, 2].min() + 0.05]
	return points[:, 2].min(), flat[:, 0].min(), flat[:, 0].max()


def rewrite(path, target, clip, mass):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.read(stream)
	bodies = [block for block in data.blocks
		if type(block).__name__.startswith("bhkRigidBody") and type(block.shape).__name__ == "bhkConvexVerticesShape"]
	if len(bodies) != 1:
		sys.exit("%s: expected one convex hull body, found %d" % (path, len(bodies)))
	body = bodies[0]
	if any(abs(v) > 1e-6 for v in (body.translation.x, body.translation.y, body.translation.z)):
		sys.exit("%s: hull body is offset from its node" % path)
	old = np.array([[v.x, v.y, v.z] for v in body.shape.vertices]) * physics.UNITS_PER_HAVOK
	points, floor = physics.track_floor_points(physics.report_points(target), clip, physics.belt_run(target))
	shape, verts, faces = physics.convex_shape(points, body.shape.material.material)
	new = verts * physics.UNITS_PER_HAVOK
	if np.abs(new[:, :2]).max() > np.abs(old[:, :2]).max() + 0.5 or new[:, 2].max() > old[:, 2].max() + 0.5:
		sys.exit("%s: reshaped hull reaches outside the old one" % path)
	if (new[:, 2] < floor(new[:, 0]) - 0.05).any() or abs(new[:, 2].min() - clip) > 0.05:
		sys.exit("%s: reshaped hull misses its floor" % path)
	body.shape = shape
	physics.set_mass_properties(body, verts, mass if mass > 0 else body.mass)
	with open(path, "wb") as stream:
		data.write(stream)
	print("%s: floor %.1f -> %.1f, flat run %.0f..%.0f, nose %.1f tail %.1f, %d verts %d faces" % (
		os.path.basename(path), old[:, 2].min(), *floor_span(new, floor),
		new[new[:, 0] >= new[:, 0].max() - 0.5][:, 2].min(), new[new[:, 0] <= new[:, 0].min() + 0.5][:, 2].min(),
		len(new), faces))


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument("target", help="asset folder name under assets/work and mod/meshes/drivables")
	ap.add_argument("clip", type=float, help="belly height, game units")
	ap.add_argument("nif", nargs="+", help="NIF basenames within the vehicle's mesh folder")
	ap.add_argument("--mass", type=float, default=0, help="defaults to the mass the body already carries")
	a = ap.parse_args()
	folder = os.path.join(physics.ROOT, "mod", "meshes", "drivables", a.target)
	for name in a.nif:
		if os.path.basename(name) != name or not name.endswith(".nif"):
			sys.exit("nif names are basenames within " + folder)
		rewrite(os.path.join(folder, name), a.target, a.clip, a.mass)


if __name__ == "__main__":
	main()
