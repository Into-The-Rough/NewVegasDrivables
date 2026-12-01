"""Rebuilds a hulk's collision as a convex hull instead of a bounding box.

A single AABB rests on whichever corner of the box touches first, so an upside down flatbed sits on
its cab roof with the whole bed floating. The support hull points already in Drivables.cpp describe
the real silhouette, and a bhkConvexVerticesShape wants exactly that.

Collision space is the vehicle's local space in game units divided by 7.

	python3 tools/build_hulk_collision.py truck_flatbed kTruckFlatbedSupportHull [--mass 400]
"""

import argparse
import os
import re
import sys

import numpy as np
from scipy.spatial import ConvexHull
from pyffi.formats.nif import NifFormat

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, "Drivables.cpp")
UNITS_PER_HAVOK = 7.0


def support_points(symbol):
	text = open(SOURCE, encoding="utf-8", errors="replace").read()
	m = re.search(re.escape(symbol) + r"\[\] = \{(.*?)\};", text, re.S)
	if not m:
		sys.exit("support hull %s not found in Drivables.cpp" % symbol)
	rows = re.findall(r"\{\s*(-?[\d.]+)f?,\s*(-?[\d.]+)f?,\s*(-?[\d.]+)f?\s*\}", m.group(1))
	return np.array([[float(a), float(b), float(c)] for a, b, c in rows])


def build(target, symbol, mass):
	pts = support_points(symbol)
	hull = ConvexHull(pts)
	verts = pts[hull.vertices] / UNITS_PER_HAVOK
	# scipy gives outward facet planes as A.x + b = 0, which is the layout the shape stores
	planes = hull.equations

	nif = os.path.join(ROOT, "mod", "meshes", "drivables", target, target + "_hulk.nif")
	data = NifFormat.Data()
	data.read(open(nif, "rb"))
	replaced = 0
	for root in data.roots:
		for block in root.tree():
			if not type(block).__name__.startswith("bhkRigidBody"):
				continue
			shape = NifFormat.bhkConvexVerticesShape()
			shape.material.material = block.shape.material.material
			shape.radius = 0.05
			shape.num_vertices = len(verts)
			shape.vertices.update_size()
			for slot, v in zip(shape.vertices, verts):
				slot.x, slot.y, slot.z, slot.w = float(v[0]), float(v[1]), float(v[2]), 0.0
			shape.num_normals = len(planes)
			shape.normals.update_size()
			for slot, p in zip(shape.normals, planes):
				slot.x, slot.y, slot.z, slot.w = float(p[0]), float(p[1]), float(p[2]), float(p[3])
			block.shape = shape
			#vertices are already in vehicle space, so the body carries no extra offset
			block.translation.x = block.translation.y = block.translation.z = 0.0
			centroid = verts.mean(axis=0)
			block.center.x, block.center.y, block.center.z = [float(c) for c in centroid]
			span = verts.max(axis=0) - verts.min(axis=0)
			x, y, z = [float(s) for s in span]
			i = block.inertia
			i.m_11 = mass / 12.0 * (y * y + z * z)
			i.m_22 = mass / 12.0 * (x * x + z * z)
			i.m_33 = mass / 12.0 * (x * x + y * y)
			for f in ("m_12", "m_13", "m_14", "m_21", "m_23", "m_24", "m_31", "m_32", "m_34"):
				setattr(i, f, 0.0)
			block.mass = mass
			replaced += 1
			print("hull %d points -> %d verts %d faces" % (len(pts), len(verts), len(planes)))
			print("span %.1f x %.1f x %.1f havok (%.0f x %.0f x %.0f units)"
				% (x, y, z, x * 7, y * 7, z * 7))
			print("centroid %.2f/%.2f/%.2f  inertia %.0f/%.0f/%.0f"
				% (centroid[0], centroid[1], centroid[2], i.m_11, i.m_22, i.m_33))
	if not replaced:
		sys.exit("no rigid body in " + nif)
	data.write(open(nif, "wb"))
	print("written ->", nif)
	return nif


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument("target")
	ap.add_argument("symbol")
	ap.add_argument("--mass", type=float, default=400.0)
	a = ap.parse_args()
	build(a.target, a.symbol, a.mass)


if __name__ == "__main__":
	main()
