#!/usr/bin/env python3
"""Move the live Highwayman shapes from atlas 0 to the body sheet.

Atlas 0 holds the body paint (Korpus) and three chrome cells. The body sheet
keeps the chrome cells as squares placed by the bake and gives every body face
its own island, so a body triangle is matched to the baked face it came from:
its source uv must lie in that face's source triangle and its position must sit
on it once the part is aligned with the build blend. Doors, bonnet, boot and
bumpers are cut from the same body, so they match the same faces. Triangles the
build blend lacks, such as the engine bay, sample only the clean rust patch,
which has a cell of its own. Shape names, vertex counts and triangle order are unchanged."""

import argparse
import json
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

import numpy as np
from pyffi.formats.nif import NifFormat

from highwayman_data import ATLAS_LAYOUTS, ATLAS_PADDING, ATLAS_SIZE, atlas_box


ROOT = Path(__file__).resolve().parents[1]
FOLDER = ROOT / "mod/meshes/drivables/highwayman"
WORK = ROOT / "assets/work/highwayman-body"
LIVE = ("highwayman_onebody.nif", "highwayman_hulk.nif", "highwayman_door_left.nif", "highwayman_door_right.nif",
	"highwayman_bonnetprop.nif", "highwayman_bootprop.nif", "highwayman_bumper_front.nif",
	"highwayman_bumper_rear.nif")
PREFIX = b"textures\\drivables\\"
SWAP = {
	PREFIX + b"highwayman_d.dds": PREFIX + b"highwayman_body_d.dds",
	PREFIX + b"highwayman_hulk_d.dds": PREFIX + b"highwayman_body_hulk_d.dds",
	PREFIX + b"highwayman_n.dds": PREFIX + b"highwayman_body_n.dds",
	PREFIX + b"highwayman_m.dds": PREFIX + b"highwayman_body_m.dds",
}
BODY = "Korpus"
#a part off its baked face by more than this takes the source island fallback
ON_FACE = 1.5
GRID = 64


def load(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def transforms(node, parent, out):
	matrix = np.array(node.get_transform().as_list(), dtype=float) @ parent
	if isinstance(node, NifFormat.NiTriShape):
		out.append((node, matrix))
	for child in getattr(node, "children", []) or []:
		if child is not None:
			transforms(child, matrix, out)
	return out


def shader(shape):
	return next((p for p in shape.properties if isinstance(p, NifFormat.BSShaderPPLightingProperty)), None)


def cell(uv):
	#atlas 0 cell under a nif uv, v down
	column, row = int(uv[0] >= 0.5), int(uv[1] >= 0.5)
	return ATLAS_LAYOUTS[0][row * 2 + column]


def cell_uv(material, uv):
	_, left, top, width, _ = atlas_box(material)
	inner = width - ATLAS_PADDING * 2
	return np.stack([(uv[..., 0] * ATLAS_SIZE - left - ATLAS_PADDING) / inner,
		1.0 - (uv[..., 1] * ATLAS_SIZE - top - ATLAS_PADDING) / inner], -1)


def island_maps(source, target):
	#one 2x3 map per packed island, fitted over every corner the island holds
	keys = {}
	parent = list(range(len(source)))

	def find(i):
		while parent[i] != i:
			parent[i] = parent[parent[i]]
			i = parent[i]
		return i

	for index in range(len(source)):
		for corner in range(3):
			key = tuple(np.round(np.concatenate([source[index, corner], target[index, corner]]), 6))
			other = keys.setdefault(key, index)
			parent[find(index)] = find(other)
	roots = np.array([find(i) for i in range(len(source))])
	maps = np.zeros((len(source), 2, 3))
	for root in np.unique(roots):
		members = roots == root
		a = source[members].reshape(-1, 2)
		a = np.concatenate([a, np.ones((len(a), 1))], 1)
		solution, *_ = np.linalg.lstsq(a, target[members].reshape(-1, 2), rcond=None)
		maps[members] = solution.T
	return maps


class Layout:
	def __init__(self):
		layout = np.load(WORK / "layout.npz")
		self.position, self.source, self.new = layout["position"], layout["source"], layout["new"]
		self.maps = island_maps(self.source, self.new)
		self.centre = self.position.mean(1)
		report = json.loads((WORK / "layout.json").read_text(encoding="utf-8"))
		self.cells = {material: np.array(corners) for material, corners in report["cells"].items()}
		self.patch = np.array(report["patch"])
		low, high = self.source.min(1), self.source.max(1)
		self.grid = {}
		for index, (a, b) in enumerate(zip(np.floor(low * GRID).astype(int), np.floor(high * GRID).astype(int))):
			for x in range(a[0], b[0] + 1):
				for y in range(a[1], b[1] + 1):
					self.grid.setdefault((x, y), []).append(index)

	def containing(self, point):
		candidates = self.grid.get(tuple(np.floor(point * GRID).astype(int)), [])
		result = []
		for index in candidates:
			a, b, c = self.source[index]
			v0, v1, v2 = b - a, c - a, point - a
			den = v0[0] * v1[1] - v1[0] * v0[1]
			if abs(den) < 1e-14:
				continue
			l1 = (v2[0] * v1[1] - v1[0] * v2[1]) / den
			l2 = (v0[0] * v2[1] - v2[0] * v0[1]) / den
			if l1 >= -1e-4 and l2 >= -1e-4 and l1 + l2 <= 1 + 1e-4:
				result.append((index, 1 - l1 - l2, l1, l2))
		return result

	def place(self, name, local):
		corners = self.cells[name]
		return corners[0] + local[..., :1] * (corners[1] - corners[0]) + local[..., 1:] * (corners[3] - corners[0])

	def chrome(self, material, uv):
		return self.place(material, cell_uv(material, uv))

	def in_patch(self, uv):
		(left, top), (right, bottom) = self.patch
		return bool(np.all((uv[:, 0] >= left) & (uv[:, 0] <= right) & (uv[:, 1] >= top) & (uv[:, 1] <= bottom)))

	def patched(self, uv):
		(left, top), (right, bottom) = self.patch
		local = np.stack([(uv[:, 0] - left) / (right - left), (bottom - uv[:, 1]) / (bottom - top)], -1)
		return self.place("patch", local)


def rigid(points, targets):
	#rotation and offset taking a part's points onto the build blend
	a, b = points.mean(0), targets.mean(0)
	u, _, vt = np.linalg.svd((points - a).T @ (targets - b))
	d = np.sign(np.linalg.det(vt.T @ u.T))
	rotation = vt.T @ np.diag([1, 1, d]) @ u.T
	return rotation, b - rotation @ a


def remap_shape(shape, matrix, layout, stats):
	data = shape.data
	uv = np.array([[t.u, t.v] for t in data.uv_sets[0]])
	points = np.array([[p.x, p.y, p.z, 1] for p in data.vertices]) @ matrix
	triangles = np.array(list(data.get_triangles()))
	new = np.full((len(triangles), 3, 2), np.nan)
	materials = [cell(uv[t].mean(0)) for t in triangles]
	body = [i for i, material in enumerate(materials) if material == BODY]
	for i, material in enumerate(materials):
		if material != BODY:
			new[i] = layout.chrome(material, uv[triangles[i]])
	if body and all(layout.in_patch(uv[triangles[i]]) for i in body):
		for i in body:
			new[i] = layout.patched(uv[triangles[i]])
		stats["patch"] += len(body)
		body = []
	source = cell_uv(BODY, uv[triangles[body]]) if body else np.zeros((0, 3, 2))
	centres = points[triangles[body], :3].mean(1) if body else np.zeros((0, 3))
	candidates = [layout.containing(s.mean(0)) for s in source]
	pairs = []
	for centre, found in zip(centres, candidates):
		if len(found) == 1:
			index, *weights = found[0]
			pairs.append((centre, np.array(weights) @ layout.position[index]))
	rotation, offset = np.eye(3), np.zeros(3)
	if len(pairs) >= 8:
		rotation, offset = rigid(np.array([p for p, _ in pairs]), np.array([q for _, q in pairs]))
		residual = np.median([np.linalg.norm(rotation @ p + offset - q) for p, q in pairs])
		stats["residual"] = max(stats.get("residual", 0), float(residual))
	for slot, (i, s, centre, found) in enumerate(zip(body, source, centres, candidates)):
		aligned = rotation @ centre + offset
		best, distance = None, np.inf
		for index, *weights in found:
			gap = np.linalg.norm(np.array(weights) @ layout.position[index] - aligned)
			if gap < distance:
				best, distance = index, gap
		if best is None or distance > ON_FACE:
			stats["fallback"] += 1
			if best is None:
				near = np.linalg.norm(layout.source.mean(1) - s.mean(0), axis=1)
				best = int(np.argmin(near + 1e-3 * np.linalg.norm(layout.centre - aligned, axis=1)))
		else:
			stats["matched"] += 1
		m = layout.maps[best]
		new[i] = s @ m[:, :2].T + m[:, 2]
	assigned = {}
	for t, corners in zip(triangles, new):
		for vertex, value in zip(t, corners):
			previous = assigned.setdefault(int(vertex), value)
			if np.abs(previous - value).max() > 1e-5:
				stats["conflicts"] += 1
	if stats["conflicts"]:
		return False
	for vertex, value in assigned.items():
		data.uv_sets[0][vertex].u = float(value[0])
		data.uv_sets[0][vertex].v = float(1.0 - value[1])
	shape.update_tangent_space()
	return True


def apply(path, layout, write):
	data = load(path)
	totals = {"shapes": 0, "matched": 0, "patch": 0, "fallback": 0, "conflicts": 0}
	retextured = set()
	for shape, matrix in transforms(data.roots[0], np.eye(4), []):
		block = shader(shape)
		if block is None or block.texture_set is None or bytes(block.texture_set.textures[0]) not in SWAP:
			continue
		stats = {"matched": 0, "patch": 0, "fallback": 0, "conflicts": 0}
		if not remap_shape(shape, matrix, layout, stats):
			raise SystemExit(f"{path.name} {shape.name.decode()}: {stats['conflicts']} shared vertices need two places")
		totals["shapes"] += 1
		for key in ("matched", "patch", "fallback"):
			totals[key] += stats[key]
		totals["residual"] = max(totals.get("residual", 0), stats.get("residual", 0))
		if id(block.texture_set) not in retextured:
			retextured.add(id(block.texture_set))
			textures = block.texture_set.textures
			for slot in range(len(textures)):
				textures[slot] = SWAP.get(bytes(textures[slot]), bytes(textures[slot]))
	if write and totals["shapes"]:
		with path.open("wb") as stream:
			data.write(stream)
	return totals


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--dry-run", action="store_true")
	args = parser.parse_args()
	layout = Layout()
	for name in LIVE:
		totals = apply(FOLDER / name, layout, not args.dry_run)
		print(name, totals)


if __name__ == "__main__":
	main()
