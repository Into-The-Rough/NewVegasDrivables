#!/usr/bin/env python3
"""Lay a dust skin over every car and truck's paint.

Each listed paint shape gets a DrvDirt twin under the same node, so the skin
rides doors, bonnets, boots and bumpers with the panel it covers. The twin keeps
only the faces that can see out of the car, sits 0.18 units proud of the paint
and carries the dust as vertex alpha: heaviest low on the body and over the
wheel arches, scaled to each car's wheel height, the rule the Highwayman's skin
was tuned with. The texture adds the fine breaks and is box projected in model
space, so it needs no paint layout. Twins are appended after their siblings,
which keeps crush shape paths and livery shape indices for everything before
them. VehicleDirt drives the opacity at runtime and keeps the skins hidden while
a car is clean. The Highwayman keeps its own skin from build_highwayman_dirt.py."""

import argparse
import json
import math
import os
import subprocess
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter
from pyffi.formats.nif import NifFormat as N

from build_vehicle_onebody import copy_vertex_data, load


ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / "mod/meshes/drivables"
TEXTURES = ROOT / "mod/textures/drivables/dirt"
WORK = ROOT / "assets/work/fleet-dust"
BLENDER = Path("/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe")
TEXCONV = Path("/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe")
PREFIX = b"DrvDirt"
DIFFUSE = b"textures\\drivables\\dirt\\vehicle_dust_d.dds"
NORMAL = b"textures\\drivables\\dirt\\vehicle_dust_n.dds"
OFFSET = 0.18
#longest skin edge in model units, the exterior test and the deposit only sample corners and centroids
REFINE = 32.0
#model units per repeat of the dust texture
TILE = 128.0
WHEELS = ("WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R")
RUNNING_GEAR = ("TrkWhl",)
#the highwayman's hub height, which the deposit falloffs below were tuned on
REFERENCE_HUB = 27.0
CARS = {
	"buggy": ("BuggyBodyBase", "BuggyBodyFrame", "BuggyBodyFabric"),
	"hotrod": ("HotrodPrimary_Body", "HotrodSecondary_Body", "HotrodPrimary_DoorFL", "HotrodSecondary_DoorFL",
		"HotrodPrimary_DoorFR", "HotrodSecondary_DoorFR", "HotrodFrontBumperPanel", "HotrodFrontBumperPanelDetail",
		"HotrodRearBumperPanel", "HotrodBootOuter"),
	"old_rusty_car": ("OldRustyCarBody", "OldRustyCarDetail", "OldRustyCarBody_DoorFL", "OldRustyCarBody_DoorFR",
		"OldRustyBonnetPanel", "OldRustyFrontBumperPanel", "OldRustyRearBumperPanel", "OldRustyBootOuter"),
	"buggy_736": ("Type73607Body", "Type73602Body", "Type736FrontBumperPanel", "Type736RearBumperPanel"),
	"corvega": ("CorvegaBodyBody_Body", "CorvegaBodyBody_DoorFL", "CorvegaBodyBody_DoorFR", "CorvegaBonnetPanel",
		"CorvegaFrontBumperPanel"),
	"truck_flatbed": ("Body_CabBed_Body", "Body_Chassis", "Body_CabBed_DoorFL", "Body_CabBed_DoorFR",
		"TruckBonnetPanel", "TruckFrontBumperPanel", "TruckRearBumperPanel"),
	"truck_army": ("Body_CabBed_Body", "Body_Chassis", "Body_CabBed_DoorFL", "Body_CabBed_DoorFR",
		"TruckArmyBonnetPanel", "TruckArmyFrontBumperPanel", "TruckArmyRearBumperPanel"),
	"truck_fire": ("Body_CabBed_Body", "Body_Chassis", "Body_CabBed_DoorFL", "Body_CabBed_DoorFR",
		"TruckFireBonnetPanel", "TruckFireFrontBumperPanel", "TruckFireRearBumperPanel"),
	"patrol_car": ("PatrolCarBody", "PatrolDoorPanel", "PatrolDoorPanelFR", "PatrolDoorJambFR", "PatrolBonnetPanel",
		"PatrolFrontBumperPanel", "PatrolRearBumperPanel"),
	"death_car": ("DeathCarBody_Body", "DeathCarBody_DoorFL", "DeathCarBody_DoorFR", "DeathCarBonnetPanel"),
	"formula": ("FormulaBody", "FormulaArmFL", "FormulaArmFR", "FormulaArmRL", "FormulaArmRR",
		"FormulaKnuckleFL", "FormulaKnuckleFR"),
	"interceptor": ("InterceptorExterior", "InterceptorTrunk", "InterceptorExterior_DoorFL",
		"InterceptorExterior_DoorFR", "InterceptorExterior_Hood", "InterceptorExterior_BumperFront",
		"InterceptorExterior_BumperRear"),
	"desoto": ("DeSotoBody", "DeSotoBody_DoorFL", "DeSotoBody_DoorFR", "DeSotoBody_DoorRL", "DeSotoBody_DoorRR",
		"DeSotoBody_Hood", "DeSotoBody_BumperFront", "DeSotoBody_BumperRear", "DeSotoBody_DeSotoBoot"),
	"hummer": ("HummerPaint", "HummerDetails", "HummerDetachBumperFCarpaint", "HummerDetachDoorLCarpaint",
		"HummerDetachDoorRCarpaint"),
	"golf_cart": ("GolfCartBody",),
	"marine-apc": ("MarineAPCHull", "MarineAPCRearRamp"),
}


def textures():
	#the highwayman skin's recipe, so every car's dust reads the same
	WORK.mkdir(parents=True, exist_ok=True)
	TEXTURES.mkdir(parents=True, exist_ok=True)
	rng = np.random.default_rng(736)
	size = 512
	noise = np.zeros((size, size), dtype=np.float32)
	for sigma, weight in [(35, .42), (10, .30), (2.5, .18), (.6, .10)]:
		layer = gaussian_filter(rng.random((size, size)), sigma, mode="wrap")
		layer = (layer - layer.min()) / (layer.max() - layer.min())
		noise += layer * weight
	coverage = np.clip((noise - .18) * 2.25, 0, .96)
	pixels = np.empty((size, size, 4), dtype=np.uint8)
	for index, base in enumerate([180, 153, 112]):
		pixels[:, :, index] = np.clip(base + (noise - .5) * 35, 0, 255)
	pixels[:, :, 3] = np.rint(coverage * 255).astype(np.uint8)
	Image.fromarray(pixels).save(WORK / "vehicle_dust_d.png")
	Image.new("RGBA", (4, 4), (128, 128, 255, 0)).save(WORK / "vehicle_dust_n.png")
	for name in ("vehicle_dust_d", "vehicle_dust_n"):
		subprocess.run([str(TEXCONV), "-nologo", "-y", "-dx9", "-m", "0", "-f", "BC3_UNORM", "-sepalpha",
			"-o", windows(TEXTURES), windows(WORK / f"{name}.png")], check=True, stdin=subprocess.DEVNULL,
			stdout=subprocess.DEVNULL)


def onebody(car):
	paths = list((MESHES / car).glob("*_onebody.nif"))
	assert len(paths) == 1, f"{car}: one onebody model expected"
	return paths[0]


def windows(path):
	return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()


def matrix(block, root):
	return np.array(block.get_transform(root).as_list(), dtype=float)


def walk(node, parent, out):
	out.append((node, parent))
	for child in getattr(node, "children", []) or []:
		if child is not None:
			walk(child, node, out)
	return out


def shader(shape):
	return next((p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty)), None)


def strip(root):
	for node, _ in walk(root, None, []):
		if isinstance(node, N.NiNode):
			for child in list(node.children):
				if child is not None and child.name.startswith(PREFIX):
					node.remove_child(child)


def occluders(root):
	vertices, triangles = [], []
	for block, _ in walk(root, None, []):
		if not isinstance(block, N.NiTriBasedGeom) or block.skin_instance or block.flags & 1 \
				or block.name.startswith(PREFIX) or shader(block) is None or not block.data:
			continue
		m = matrix(block, root)
		points = np.array([v.as_list() for v in block.data.vertices]) @ m[:3, :3] + m[3, :3]
		triangles.append(np.array(list(block.data.get_triangles())) + sum(len(v) for v in vertices))
		vertices.append(points)
	return np.concatenate(vertices), np.concatenate(triangles)


def refine(shape):
	points = [np.array(v.as_list()) for v in shape.data.vertices]
	normals = [np.array(n.as_list()) for n in shape.data.normals]
	triangles = [tuple(int(i) for i in t) for t in shape.data.get_triangles()]
	limit = REFINE / shape.scale
	while True:
		middles = {}
		for t in triangles:
			for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
				key = (min(a, b), max(a, b))
				if key not in middles and np.linalg.norm(points[a] - points[b]) > limit:
					points.append((points[a] + points[b]) / 2)
					normal = normals[a] + normals[b]
					normals.append(normal / max(np.linalg.norm(normal), 1e-9))
					middles[key] = len(points) - 1
		if not middles:
			break
		split = []
		for t in triangles:
			mids = [middles.get((min(a, b), max(a, b))) for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0]))]
			count = sum(m is not None for m in mids)
			if not count:
				split.append(t)
			elif count == 3:
				(a, b, c), (ab, bc, ca) = t, mids
				split += [(a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)]
			else:
				#rotate the split edge to ab, and for two splits the whole edge to ca
				r = next(i for i in range(3) if mids[i] is not None and (count == 1 or mids[(i + 2) % 3] is None))
				a, b, c = t[r:] + t[:r]
				ab, bc, _ = mids[r:] + mids[:r]
				split += [(a, ab, c), (ab, b, c)] if count == 1 else [(ab, b, bc), (a, ab, bc), (a, bc, c)]
		triangles = split
	data = N.NiTriShapeData()
	data.num_vertices = len(points)
	data.has_vertices = data.has_normals = True
	data.num_uv_sets = shape.data.num_uv_sets
	data.has_uv = shape.data.has_uv
	data.consistency_flags = shape.data.consistency_flags
	data.vertices.update_size()
	data.normals.update_size()
	data.uv_sets.update_size()
	for vertex, normal, point, direction in zip(data.vertices, data.normals, points, normals):
		vertex.x, vertex.y, vertex.z = (float(x) for x in point)
		normal.x, normal.y, normal.z = (float(x) for x in direction)
	data.set_triangles(triangles)
	return data


def faces(shape, root, data):
	m = matrix(shape, root)
	points = np.array([v.as_list() for v in data.vertices]) @ m[:3, :3] + m[3, :3]
	normals = np.array([v.as_list() for v in data.normals]) @ m[:3, :3]
	triangles = np.array(list(data.get_triangles()))
	corners = points[triangles]
	face = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
	length = np.linalg.norm(face, axis=1)
	valid = length > 1e-8
	face[valid] /= length[valid, None]
	#winding is not trusted, the smooth normals say which side is out
	flip = np.einsum("ij,ij->i", face, normals[triangles].sum(1)) < 0
	face[flip] *= -1
	return triangles, corners.mean(1), face, valid


class Deposit:
	def __init__(self, root):
		nodes = {b.name.decode(): b for b, _ in walk(root, None, []) if isinstance(b, N.NiNode) and b.name}
		self.wheels = [matrix(nodes[name], root)[3, :3] for name in WHEELS if name in nodes]
		assert len(self.wheels) >= 3, "a car needs its wheel nodes"
		self.scale = float(np.mean([w[2] for w in self.wheels])) / REFERENCE_HUB
		#a track throws dust along its whole run, so every road wheel raises an arch
		self.wheels += [matrix(node, root)[3, :3] for name, node in nodes.items() if name.startswith(RUNNING_GEAR)]

	def __call__(self, point, normal):
		s = self.scale
		x, y, z = point
		lower = math.exp(-max(0.0, z - 25 * s) / (48 * s))
		arches = max(math.exp(-((x - w[0]) / (48 * s)) ** 2 - ((z - w[2] - 16 * s) / (46 * s)) ** 2) for w in self.wheels)
		side = min(1.0, abs(normal[1]))
		mottling = .87 + .13 * math.sin(x * .067 + y * .093 + z * .11)
		return min(.98, (.08 + .64 * lower + .24 * arches * side) * mottling)


def properties(shape):
	alpha = N.NiAlphaProperty()
	alpha.flags = 4845
	alpha.threshold = 0
	material = N.NiMaterialProperty()
	material.name = b"dust"
	for colour in (material.ambient_color, material.diffuse_color):
		colour.r = colour.g = colour.b = 1
	for colour in (material.specular_color, material.emissive_color):
		colour.r = colour.g = colour.b = 0
	material.alpha = 1
	material.glossiness = 1
	lighting = N.BSShaderPPLightingProperty()
	#pyffi leaves enum defaults at zero, native setup discards that shader selector
	lighting.shader_type = N.BSShaderType.SHADERDEFAULT
	lighting.shader_flags.sf_specular = False
	lighting.shader_flags.sf_skinned = False
	lighting.shader_flags.sf_vertex_alpha = True
	lighting.shader_flags.sf_z_buffer_test = True
	lighting.shader_flags_2.sf_2_z_buffer_write = False
	lighting.shader_flags_2.sf_2_vertex_colors = True
	lighting.texture_set = N.BSShaderTextureSet()
	lighting.texture_set.num_textures = 6
	lighting.texture_set.textures.update_size()
	lighting.texture_set.textures[0] = DIFFUSE
	lighting.texture_set.textures[1] = NORMAL
	for block in (alpha, material, lighting):
		shape.add_property(block)


def skin(source, parent, root, keep, deposit, refined):
	triangles = [tuple(int(i) for i in t) for t, k in zip(refined.get_triangles(), keep) if k]
	used = sorted({i for t in triangles for i in t})
	remap = {old: new for new, old in enumerate(used)}
	data = copy_vertex_data(refined, used, [tuple(remap[i] for i in t) for t in triangles])
	data.has_vertex_colors = True
	data.vertex_colors.update_size()
	if not data.extra_vectors_flags:
		data.extra_vectors_flags = 16
		data.tangents.update_size()
		data.bitangents.update_size()
	m = matrix(source, root)
	for i, old in enumerate(used):
		local = np.array(refined.vertices[old].as_list())
		local_normal = np.array(refined.normals[old].as_list())
		point = local @ m[:3, :3] + m[3, :3]
		normal = local_normal @ m[:3, :3]
		normal /= max(np.linalg.norm(normal), 1e-9)
		colour = data.vertex_colors[i]
		colour.r = colour.g = colour.b = 1
		colour.a = deposit(point, normal)
		vertex = data.vertices[i]
		vertex.x, vertex.y, vertex.z = local + local_normal * OFFSET
		axis = int(np.argmax(np.abs(normal)))
		u, v = [point[a] for a in range(3) if a != axis]
		data.uv_sets[0][i].u = u / TILE
		data.uv_sets[0][i].v = -v / TILE
	data.update_center_radius()
	shape = N.NiTriShape()
	shape.name = PREFIX + source.name
	shape.flags = 15
	shape.translation.x, shape.translation.y, shape.translation.z = (
		source.translation.x, source.translation.y, source.translation.z)
	shape.rotation = source.rotation
	shape.scale = source.scale
	shape.data = data
	properties(shape)
	parent.add_child(shape)
	shape.update_tangent_space()
	return {"name": shape.name.decode(), "parent": parent.name.decode(), "triangles": len(triangles),
		"of": int(source.data.num_triangles), "alpha": [round(min(c.a for c in data.vertex_colors), 3),
		round(max(c.a for c in data.vertex_colors), 3)]}


def candidates(car):
	path = onebody(car)
	model = load(path)
	root = model.roots[0]
	strip(root)
	vertices, triangles = occluders(root)
	pairs = {b.name.decode(): (b, p) for b, p in walk(root, None, []) if isinstance(b, N.NiTriBasedGeom) and b.name}
	centres, normals, owners = [], [], []
	for name in CARS[car]:
		assert name in pairs, f"{car}: no {name}"
		shape, _ = pairs[name]
		assert not shape.skin_instance, f"{car}: {name} is skinned"
		refined = refine(shape)
		_, centre, normal, valid = faces(shape, root, refined)
		centres.append(centre)
		normals.append(normal)
		owners.append((name, valid, refined))
	np.savez(WORK / f"{car}.npz", vertices=vertices, triangles=triangles, centres=np.concatenate(centres),
		normals=np.concatenate(normals))
	return model, owners, pairs


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("cars", nargs="*", default=list(CARS))
	parser.add_argument("--no-textures", action="store_true")
	args = parser.parse_args()
	WORK.mkdir(parents=True, exist_ok=True)
	if not args.no_textures:
		textures()
	prepared = {car: candidates(car) for car in args.cars}
	subprocess.run([str(BLENDER), "--background", "--python", windows(Path(__file__).with_name("dust_exterior.py")), "--"]
		+ [windows(WORK / f"{car}.npz") for car in args.cars], check=True, stdin=subprocess.DEVNULL,
		stdout=subprocess.DEVNULL)
	report = {}
	for car, (model, owners, pairs) in prepared.items():
		root = model.roots[0]
		exterior = np.load(WORK / f"{car}_exterior.npy")
		deposit = Deposit(root)
		offset, skins = 0, []
		for name, valid, refined in owners:
			keep = exterior[offset:offset + len(valid)] & valid
			offset += len(valid)
			shape, parent = pairs[name]
			if keep.any():
				skins.append(skin(shape, parent, root, keep, deposit, refined))
		assert offset == len(exterior)
		path = onebody(car)
		temporary = path.with_suffix(".dust.tmp")
		with temporary.open("wb") as stream:
			model.write(stream)
		temporary.replace(path)
		report[car] = skins
		print(car, sum(s["triangles"] for s in skins), "dust triangles over", len(skins), "panels", flush=True)
	(WORK / "report.json").write_text(json.dumps(report, indent="\t") + "\n", encoding="utf-8")


if __name__ == "__main__":
	main()
