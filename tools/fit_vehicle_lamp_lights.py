#!/usr/bin/env python3
"""Lay every headlamp's glow and smashed face onto its glass and start its beam there.

The fleet tools gave each lamp one flat disc a fixed step in front of the anchor,
so on domed, tilted or recessed lamps the light floated or sank into the glass
and overhung the bezel. Here each disc is redrawn as a fine mesh draped onto the
lamp: every vertex is cast straight back onto the frontmost surface and lifted
just off it along that surface's normal. The disc covers the glass only, the
glass measured off depth maps cast straight back over each lamp, with both lamps
of a pair under one anchor. Each anchor moves between its lamps so its beam
starts just ahead of the glass. The Highwayman's lamps are fitted from its lens mesh by
build_highwayman_lamps.py."""

import math
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED="0"))

import numpy as np
from pyffi.formats.nif import NifFormat as N


ROOT = Path(__file__).resolve().parents[1]
#lamp glass per side as (y, z, radius), read off depth maps cast straight back over each lamp;
#a right side left out mirrors the left, two entries are a pair of lamps sharing one anchor
LAMPS = {
	"buggy": {"L": [(28.2, 39.1, 7.0)]},
	"buggy_736": {"L": [(42.7, 68.5, 6.5)]},
	"corvega": {"L": [(77.2, 67.8, 7.0)]},
	"death_car": {"L": [(48.7, 93.0, 0)], "R": [(-54.5, 91.2, 0)]},
	"desoto": {"L": [(67.6, 61.8, 6.3), (51.9, 61.8, 6.3)]},
	"hotrod": {"L": [(36.0, 61.8, 7.0)]},
	"hummer": {"L": [(33.2, 172.8, 7.5)]},
	"interceptor": {"L": [(53.5, 56.7, 8.0)]},
	"old_rusty_car": {"L": [(57.0, 71.0, 7.0)]},
	"patrol_car": {"L": [(53.8, 69.0, 11.0)], "R": [(-60.7, 69.0, 11.0)]},
	"truck_flatbed": {"L": [(97.0, 104.7, 16.0)]},
	"truck_army": {"L": [(97.0, 104.7, 16.0)]},
	"truck_fire": {"L": [(98.0, 103.1, 16.0)]},
}
SKIP = ("Glow", "Dead", "Cone", "DrvDirt", "##")
GLOW_LIFT = .15
DEAD_LIFT = .25
CONE_CLEAR = .5
#surface this far behind the lamp's centre glass is off the lamp
OFF_LAMP = 6.0
RINGS = 10
SEGMENTS = 32


def load(path):
	data = N.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def matrix(block, root):
	return np.array(block.get_transform(root).as_list(), dtype=float)


def parents(root):
	result = {}
	for block in root.tree():
		if isinstance(block, N.NiNode):
			for child in block.children:
				if child is not None:
					result[id(child)] = block
	return result


class Front:
	#the car's frontmost opaque surface, cast along -x
	def __init__(self, model):
		root = model.roots[0]
		corners = []
		for block in model.blocks:
			if not isinstance(block, N.NiTriShape) or not block.data or block.skin_instance or block.flags & 1:
				continue
			if any(k in block.name.decode() for k in SKIP):
				continue
			m = matrix(block, root)
			points = np.array([v.as_list() for v in block.data.vertices]) @ m[:3, :3] + m[3, :3]
			triangles = np.array(list(block.data.get_triangles()))
			if len(triangles):
				corners.append(points[triangles])
		self.corners = np.concatenate(corners)
		a, b, c = self.corners[:, 0], self.corners[:, 1], self.corners[:, 2]
		self.a, self.e1, self.e2 = a, b - a, c - a
		normal = np.cross(self.e1, self.e2)
		self.normal = normal / np.maximum(np.linalg.norm(normal, axis=1, keepdims=True), 1e-12)
		self.low = self.corners[:, :, 1:].min(1)
		self.high = self.corners[:, :, 1:].max(1)

	def cast(self, y, z):
		near = (self.low[:, 0] <= y) & (self.high[:, 0] >= y) & (self.low[:, 1] <= z) & (self.high[:, 1] >= z)
		if not near.any():
			return None
		index = np.flatnonzero(near)
		origin = np.array([1e5, y, z])
		direction = np.array([-1.0, 0, 0])
		e1, e2, a = self.e1[index], self.e2[index], self.a[index]
		h = np.cross(direction, e2)
		det = np.einsum("ij,ij->i", e1, h)
		valid = np.abs(det) > 1e-12
		inverse = np.where(valid, 1 / np.where(valid, det, 1), 0)
		s = origin - a
		u = inverse * np.einsum("ij,ij->i", s, h)
		q = np.cross(s, e1)
		v = inverse * (q @ direction)
		t = inverse * np.einsum("ij,ij->i", e2, q)
		hit = valid & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 0)
		if not hit.any():
			return None
		best = np.flatnonzero(hit)[np.argmin(t[hit])]
		normal = self.normal[index[best]]
		if normal[0] < 0:
			normal = -normal
		return 1e5 - t[best], normal


def drape(front, y, z, radius, lift, fallback):
	points, normals, plane = [], [], []
	centre = front.cast(y, z)
	glass = centre[0] if centre is not None else fallback
	for ring in range(RINGS + 1):
		fraction = ring / RINGS
		for segment in range(1 if ring == 0 else SEGMENTS):
			a = 2 * math.pi * segment / SEGMENTS
			py, pz = y + radius * fraction * math.cos(a), z + radius * fraction * math.sin(a)
			hit = front.cast(py, pz)
			if ring and (hit is None or hit[0] < glass - OFF_LAMP):
				#fallen off the lamp, this spoke stops where the glass ended
				inward = 0 if ring == 1 else 1 + (ring - 2) * SEGMENTS + segment
				points.append(points[inward].copy())
				normals.append(normals[inward])
			else:
				x, normal = hit if hit is not None else (fallback, np.array([1.0, 0, 0]))
				points.append(np.array([x, py, pz]) + normal * lift)
				normals.append(normal)
			plane.append((fraction * math.cos(a), fraction * math.sin(a)))
	triangles = [(0, 1 + i, 1 + (i + 1) % SEGMENTS) for i in range(SEGMENTS)]
	for ring in range(1, RINGS):
		inner, outer = 1 + (ring - 1) * SEGMENTS, 1 + ring * SEGMENTS
		for i in range(SEGMENTS):
			j = (i + 1) % SEGMENTS
			triangles += [(inner + i, outer + i, outer + j), (inner + i, outer + j, inner + j)]
	return np.array(points), np.array(normals), np.array(plane), triangles


def fill(shape, root, points, normals, plane, triangles, glow):
	m = matrix(shape, root)
	inverse = np.linalg.inv(m[:3, :3])
	local, local_normals = (points - m[3, :3]) @ inverse, normals @ inverse
	old = shape.data
	data = N.NiTriShapeData()
	data.num_vertices = len(local)
	data.has_vertices = data.has_normals = True
	data.num_uv_sets = 1
	data.has_vertex_colors = old.has_vertex_colors
	data.extra_vectors_flags = old.extra_vectors_flags
	for array in (data.vertices, data.normals, data.uv_sets, data.vertex_colors, data.tangents, data.bitangents):
		array.update_size()
	radius = np.hypot(plane[:, 0], plane[:, 1])
	for i, (p, n, (u, v)) in enumerate(zip(local, local_normals, plane)):
		data.vertices[i].x, data.vertices[i].y, data.vertices[i].z = p
		n = n / max(float(np.linalg.norm(n)), 1e-9)
		data.normals[i].x, data.normals[i].y, data.normals[i].z = n
		data.uv_sets[0][i].u, data.uv_sets[0][i].v = .5 + .5 * u, .5 - .5 * v
		if data.has_vertex_colors:
			colour = data.vertex_colors[i]
			colour.r = colour.g = colour.b = 1
			colour.a = float(np.clip((1 - radius[i]) / .45, 0, 1)) if glow else 1.0
	#spokes stopped at the lamp edge leave faces with no area, those are dropped
	a, b, c = (local[[t[k] for t in triangles]] for k in range(3))
	keep = np.linalg.norm(np.cross(b - a, c - a), axis=1) > 1e-6
	triangles = [t for t, k in zip(triangles, keep) if k]
	#the face is wound to look out of the lamp, along the surface normal
	a, b, c = (local[[t[k] for t in triangles]] for k in range(3))
	facing = np.einsum("ij,ij->i", np.cross(b - a, c - a), local_normals[[t[0] for t in triangles]])
	if (facing < 0).mean() > .5:
		triangles = [(t[0], t[2], t[1]) for t in triangles]
	data.set_triangles(triangles)
	data.consistency_flags = old.consistency_flags
	data.update_center_radius()
	shape.data = data
	if data.extra_vectors_flags:
		shape.update_tangent_space()


def place(anchor, parent, root, point):
	#keep the anchor's model rotation, move its origin to a model-space point
	m = matrix(parent, root)
	local = (point - m[3, :3]) @ np.linalg.inv(m[:3, :3])
	anchor.translation.x, anchor.translation.y, anchor.translation.z = (float(v) for v in local)


def lamps(vehicle, side):
	table = LAMPS[vehicle]
	if side in table:
		return table[side]
	return [(-y, z, radius) for y, z, radius in table["L"]]


def merge(parts):
	points, normals, plane, triangles = [], [], [], []
	for p, n, uv, t in parts:
		triangles += [tuple(i + len(points) for i in tri) for tri in t]
		points += list(p)
		normals += list(n)
		plane += list(uv)
	return np.array(points), np.array(normals), np.array(plane), triangles


def fit(vehicle):
	path = ROOT / f"mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif"
	model = load(path)
	root = model.roots[0]
	front = Front(model)
	shapes = {b.name.decode(): b for b in model.blocks if isinstance(b, N.NiTriShape)}
	nodes = {b.name.decode(): b for b in model.blocks if isinstance(b, N.NiNode)}
	owner = parents(root)
	report = []
	for side in "LR":
		glass = lamps(vehicle, side)
		depth = []
		for y, z, radius in glass:
			hit = front.cast(y, z)
			assert hit is not None, (vehicle, side, y, z)
			#the frontmost glass across the lamp, so a dent or a hole at its centre cannot sink the beam
			surface = drape(front, y, z, radius, 0, hit[0])[0][:, 0].max() if radius else hit[0]
			depth.append(surface)
		anchor = nodes[f"Headlight{side}"]
		cone = shapes[f"HeadlightCone{side}"]
		start = np.array([v.as_list() for v in cone.data.vertices])[:, 0].min() + cone.translation.x
		centre = np.array([max(depth) + CONE_CLEAR - start, np.mean([g[0] for g in glass]), np.mean([g[1] for g in glass])])
		place(anchor, owner[id(anchor)], root, centre)
		for name, lift, glow in ((f"HeadlampGlow{side}", GLOW_LIFT, True), (f"HeadlampDead{side}", DEAD_LIFT, False)):
			if name in shapes:
				parts = [drape(front, y, z, radius, lift, x) for (y, z, radius), x in zip(glass, depth)]
				fill(shapes[name], root, *merge(parts), glow)
		report.append(f"{side} " + ", ".join(f"y {y:.1f} z {z:.1f} glass x {x:.1f} r {r:.1f}" for (y, z, r), x in zip(glass, depth)))
	with path.open("wb") as stream:
		model.write(stream)
	return report


def main():
	for vehicle in sys.argv[1:] or LAMPS:
		print(vehicle.ljust(14), " | ".join(fit(vehicle)), flush=True)


if __name__ == "__main__":
	main()
