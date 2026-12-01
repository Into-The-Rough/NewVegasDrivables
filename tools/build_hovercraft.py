"""Build the hovercraft as a one-body boat on the Old Rusty Boat marine model, plus its wreck.

reads assets/work/hovercraft/geometry.json and extract_report.json, writes mod/meshes/drivables/hovercraft and
the build report the records, profile and validator read.
"""
import json
import math
import os
import sys
import time
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED="0"))
if not hasattr(time, "clock"):
	time.clock = time.perf_counter

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_alien_craft import Mesh, make_shape, clone_block, set_rows
from build_boat02 import clip_convex
from build_phys_proxy import convex_shape
from build_vertibird_onebody import load, find, make_node
from add_vehicle_headlamp_lenses import build_disc, build_glow_disc
import hovercraft_helm

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / "assets/work/hovercraft"
OUT = ROOT / "mod/meshes/drivables/hovercraft"
MASS = 900.0
#dynamics/BoatDynamics.h kWaterline, the hull floats with this local height at the surface
WATERLINE = 68.0
FLOOR = 104.0
#fit_hovercraft_driver.py's clip: seat pivot, pelvis on the saddle, eye ahead of and above the pelvis
PILOT_IDLE = 0x47B49F
SEAT = (20.0, 0.0, 57.8)
EYE_FROM_PELVIS = (31.06, 0.0, 47.84)
PELVIS = (15.0, 0.0, 135.0)
#the source handlebar grips and bow lamp lenses
GRIPS = ((62.75, 22.15, 143.25), (62.75, -22.15, 143.25))
LAMPS = (("L", 50.0), ("R", -50.0))
LAMP = (96.0, 146.3)
DECK_STAND_XY = (116.0, 32.0)
#the port footwell under the pillion's left foot, midway between the saddle and the side wall. the socket stands 3 units
#over the floor as Old Rusty Boat's BoatPassengerExit sockets do, SeatOccupancy releases the pillion there
PASSENGER_EXIT_XY = (-4.0, 34.6)
#the prop mount turns local z onto the hull's x axis, BoatRuntime spins BoatPropeller about local z
MOUNT = np.array(((0, 0, -1), (0, 1, 0), (1, 0, 0)), float)
SHEETS = ("body", "turbine", "skirt", "panel", "engine", "parts")


def materials(donor, sheet, wreck):
	props = []
	for source in donor.properties:
		if not isinstance(source, (N.BSShaderPPLightingProperty, N.NiMaterialProperty)):
			continue
		prop = clone_block(source)
		if isinstance(prop, N.BSShaderPPLightingProperty):
			prop.texture_set = clone_block(prop.texture_set)
			for i in range(prop.texture_set.num_textures):
				prop.texture_set.textures[i] = b""
			stem = "textures\\drivables\\hovercraft_" + sheet
			prop.texture_set.textures[0] = (stem + ("_wreck_d.dds" if wreck else "_d.dds")).encode()
			prop.texture_set.textures[1] = (stem + "_n.dds").encode()
			prop.shader_flags.sf_skinned = 0
		else:
			prop.name = ("hovercraft_" + sheet).encode()
			prop.alpha = 1
			prop.glossiness = 14 if sheet == "skirt" else 22
			prop.specular_color.r = prop.specular_color.g = prop.specular_color.b = 0.12
		props.append(prop)
	return props


def mesh(part, props, offset=np.zeros(3), rotation=np.eye(3)):
	positions = (np.array(part["vertices"]) - offset) @ rotation.T
	normals = np.array(part["normals"]) @ rotation.T
	return Mesh(part["name"], positions, normals, None, np.array(part["uvs"]), np.array(part["triangles"]), props)


def support(points, count=60):
	"""the extreme points along a fibonacci set of directions, a hull the validator's vertex cap accepts"""
	k = np.arange(count) + 0.5
	polar = np.arccos(1 - 2 * k / count)
	azimuth = np.pi * (1 + 5 ** 0.5) * k
	directions = np.stack((np.cos(azimuth) * np.sin(polar), np.sin(azimuth) * np.sin(polar), np.cos(polar)), 1)
	return points[np.unique(np.argmax(points @ directions.T, axis=0))]


def piece(points, planes, count=60):
	#each plane keeps n.p + d <= 0
	points = support(points, count * 2)
	for normal, distance in planes:
		points = clip_convex(points, np.array(normal, float), distance)
	return support(np.asarray(points), count)


def collision(sources, root, rigid):
	def cloud(*names, rule=lambda p: np.ones(len(p), bool)):
		points = np.vstack([np.array(sources[n]["vertices"]) for n in names])
		return points[rule(points)]
	x, y, z = 0, 1, 2
	pieces = {
		"hull": piece(cloud("skirt", "body"), [((0, 0, 1), -FLOOR)]),
		"port": piece(cloud("body", "skirt", rule=lambda p: (p[:, y] > 40) & (p[:, z] < 136)),
			[((0, -1, 0), 48), ((0, 0, -1), FLOOR - 0.5)]),
		"starboard": piece(cloud("body", "skirt", rule=lambda p: (p[:, y] < -40) & (p[:, z] < 136)),
			[((0, 1, 0), 48), ((0, 0, -1), FLOOR - 0.5)]),
		"bow": piece(cloud("body", "skirt", "parts", "engine", rule=lambda p: (p[:, x] > 96) & (p[:, z] < 140)),
			[((-1, 0, 0), 100), ((0, 0, -1), FLOOR - 0.5)]),
		"dash": piece(cloud("panel", "body", rule=lambda p: (p[:, x] > 52) & (p[:, x] < 104) & (np.abs(p[:, y]) < 48)),
			[((-1, 0, 0), 55), ((1, 0, 0), -102), ((0, 0, -1), FLOOR - 0.5)]),
		"saddle": piece(cloud("panel", rule=lambda p: (p[:, x] > -32) & (p[:, x] < 57) & (np.abs(p[:, y]) < 22)),
			[((-1, 0, 0), -28), ((1, 0, 0), -55)]),
		"backrest": piece(cloud("panel", rule=lambda p: (p[:, x] < -26) & (np.abs(p[:, y]) < 22)),
			[((1, 0, 0), 28)]),
		"stern": piece(cloud("body", "skirt", rule=lambda p: (p[:, x] < -90) & (p[:, z] < 140)),
			[((1, 0, 0), 94), ((0, 0, -1), FLOOR - 0.5)]),
		"engine": piece(cloud("engine", rule=lambda p: (p[:, x] > -100) & (p[:, x] < -40) & (np.abs(p[:, y]) < 40)),
			[((0, 0, -1), FLOOR - 0.5)]),
		"duct": piece(cloud("turbine", rule=lambda p: (p[:, x] > -172) & (p[:, x] < -100)), []),
	}
	shape = N.bhkListShape()
	shape.material.material = 5
	for i in range(6):
		shape.unknown_floats[i] = -0.0 if i in (2, 5) else 0.0
	stats = {}
	for name, points in pieces.items():
		child, verts, planes = convex_shape(points, 5)
		child.radius = 0.01
		shape.add_shape(child)
		stats[name] = {"vertices": len(verts), "planes": planes,
			"min": points.min(0).round(2).tolist(), "max": points.max(0).round(2).tolist()}
	for i in range(shape.num_unknown_ints):
		shape.unknown_ints[i] = 0
	rigid.shape = shape
	rigid.mass = MASS
	#the boat model's centre of mass height, its float stations and screw lever from here
	rigid.center.x, rigid.center.y, rigid.center.z, rigid.center.w = 0, 0, 65 / 7, 0
	rigid.translation.x = rigid.translation.y = rigid.translation.z = rigid.translation.w = 0
	rigid.rotation.x = rigid.rotation.y = rigid.rotation.z = 0
	rigid.rotation.w = 1
	rigid.motion_system, rigid.quality_type = 3, 5
	rigid.linear_damping, rigid.angular_damping = 0, 0.05
	rigid.friction, rigid.restitution = 0.6, 0.05
	rigid.havok_col_filter.layer = rigid.havok_col_filter_copy.layer = 35
	for row in range(1, 4):
		for col in range(1, 5):
			setattr(rigid.inertia, f"m_{row}{col}", 0)
	every = np.vstack([np.array(s["vertices"]) for s in sources.values()])
	dimensions = np.ptp(every, axis=0) / 7
	for i in range(3):
		setattr(rigid.inertia, f"m_{i + 1}{i + 1}", float(MASS * sum(dimensions[j] ** 2 for j in range(3) if j != i) / 12))
	return pieces, stats


def headlights(body):
	anchors = []
	for side, y in LAMPS:
		anchor = make_node(f"Headlight{side}", (LAMP[0], y, LAMP[1]))
		body.add_child(anchor)
		anchors.append([LAMP[0], y, LAMP[1]])
		for kind in ("HeadlightCone", "HeadlampGlow", "HeadlampDead"):
			#fresh parses retain private render-pass caches for every effect
			car = load(ROOT / "mod/meshes/drivables/highwayman/highwayman_onebody.nif")
			effect = find(car.roots[0], kind + "L")
			effect.name = (kind + side).encode()
			effect.flags = 15
			effect.controller = None
			if kind == "HeadlightCone":
				effect.scale = 0.55
			if kind == "HeadlampGlow":
				effect.data = build_glow_disc(7)
			if kind == "HeadlampDead":
				effect.data = build_disc(5.5)
			anchor.add_child(effect)
	return anchors


def vertical_top(points, xy):
	"""highest solid z of a convex piece above a plan point, None when the column misses it"""
	from scipy.spatial import ConvexHull
	hull = ConvexHull(points)
	low, high = -math.inf, math.inf
	for nx, ny, nz, d in hull.equations:
		value = nx * xy[0] + ny * xy[1] + d
		if abs(nz) < 1e-9:
			if value > 0:
				return None
		elif nz > 0:
			high = min(high, -value / nz)
		else:
			low = max(low, -value / nz)
	return high if low <= high else None


def build(wreck):
	sources = {part["name"]: part for part in json.loads((WORK / "geometry.json").read_text())}
	extract = json.loads((WORK / "extract_report.json").read_text())
	rig = load(ROOT / "mod/meshes/drivables/hoverbike/hoverbike_onebody.nif")
	root = rig.roots[0]
	root.name = b"hovercraft"
	#the donor's hover wash and wake emitters belong to the hoverbike
	for child in list(root.children):
		if child is not None and child.name != b"Bip01":
			root.remove_child(child)
	rot = find(root, "RotControl")
	for child in list(rot.children):
		rot.remove_child(child)
	for node in root.tree():
		if isinstance(node, N.NiAVObject):
			node.controller = None
	body = make_node("Body", (0, 0, 0))
	rot.add_child(body)
	donor_root = load(ROOT / "mod/meshes/drivables/hotrod/hotrod_onebody.nif").roots[0]
	donor = next(n for n in donor_root.tree() if isinstance(n, N.NiTriShape)
		and not any(isinstance(p, N.NiAlphaProperty) for p in n.properties))
	props = {sheet: materials(donor, sheet, wreck) for sheet in SHEETS}
	names = {"body": "HovercraftHull", "skirt": "HovercraftSkirt", "panel": "HovercraftCockpit",
		"engine": "HovercraftEngine", "turbine": "HovercraftDuct", "parts": "HovercraftFittings"}
	helm_mask, helm_pivot, axis = hovercraft_helm.split(sources["panel"])
	parts = dict(sources, panel=hovercraft_helm.subset(sources["panel"], ~helm_mask))
	for key, label in names.items():
		body.add_child(make_shape(label, mesh(parts[key], props[parts[key]["material"]])))
	#BoatRuntime overwrites BoatHelm's rotation with a z turn, the column node carries the stem's rake
	rows = hovercraft_helm.column_rows(axis)
	column = make_node("BoatHelmColumn", tuple(helm_pivot))
	set_rows(column, rows)
	helm = make_node("BoatHelm", (0, 0, 0))
	helm.add_child(make_shape("HovercraftHelm", mesh(hovercraft_helm.subset(sources["panel"], helm_mask), props["panel"], helm_pivot, rows)))
	column.add_child(helm)
	body.add_child(column)
	fan = np.array(extract["fan_centre"])
	mount = make_node("BoatPropMount", tuple(fan))
	set_rows(mount, MOUNT)
	prop = make_node("BoatPropeller", (0, 0, 0))
	prop.add_child(make_shape("HovercraftFan", mesh(sources["rotor"], props["turbine"], fan, MOUNT)))
	mount.add_child(prop)
	body.add_child(mount)
	vanes = np.array(sources["rudder"]["vertices"])
	#one pivot for both vanes, the runtime turns a single BoatRudder node
	rudder_pivot = np.array(((vanes[:, 0].min() + vanes[:, 0].max()) / 2, 0.0, (vanes[:, 2].min() + vanes[:, 2].max()) / 2))
	rudder = make_node("BoatRudder", tuple(rudder_pivot))
	rudder.add_child(make_shape("HovercraftRudders", mesh(sources["rudder"], props["turbine"], rudder_pivot)))
	body.add_child(rudder)
	lamps = headlights(body)
	rigid = root.collision_object.body
	pieces, stats = collision(sources, root, rigid)
	tops = [t for t in (vertical_top(p, DECK_STAND_XY) for p in pieces.values()) if t is not None]
	stand = [DECK_STAND_XY[0], DECK_STAND_XY[1], round(max(tops) + 2.5, 2)]
	body.add_child(make_node("BoatDeckStand", tuple(stand)))
	tops = [t for t in (vertical_top(p, PASSENGER_EXIT_XY) for p in pieces.values()) if t is not None]
	release = [PASSENGER_EXIT_XY[0], PASSENGER_EXIT_XY[1], round(max(tops) + 3.0, 2)]
	body.add_child(make_node("BoatPassengerExit1", tuple(release)))
	OUT.mkdir(parents=True, exist_ok=True)
	path = OUT / ("hovercraft_hulk.nif" if wreck else "hovercraft_onebody.nif")
	with path.open("wb") as stream:
		rig.write(stream)
	every = np.vstack([np.array(s["vertices"]) for s in sources.values()])
	pelvis = np.array(PELVIS)
	seat = np.array(SEAT)
	eye = pelvis + EYE_FROM_PELVIS
	return {
		"file": str(path.relative_to(ROOT)), "mass": MASS, "waterline": WATERLINE, "floor": FLOOR,
		"bounds": [*np.floor(every.min(0)).astype(int).tolist(), *np.ceil(every.max(0)).astype(int).tolist()],
		"triangles": {name: len(part["triangles"]) for name, part in sources.items()},
		"triangle_total": sum(len(part["triangles"]) for part in sources.values()),
		"collision": stats, "collision_parts": len(pieces),
		"deck_stand": stand, "passenger_exit": release, "headlights": lamps, "fan_centre": fan.round(3).tolist(),
		"rudder_pivot": rudder_pivot.round(3).tolist(),
		"helm": {"pivot": helm_pivot.round(3).tolist(), "axis": axis.round(5).tolist(), "triangles": int(helm_mask.sum())},
		"driver_idle": f"{PILOT_IDLE:06X}",
		"driver_seat": seat.round(2).tolist(), "pelvis": list(PELVIS), "eye": eye.round(2).tolist(),
		"grips": [list(g) for g in GRIPS], "skirt_bottom": round(float(np.array(sources["skirt"]["vertices"])[:, 2].min()), 2),
	}


def main():
	report = build(False)
	build(True)
	(OUT / "build_report.json").write_text(json.dumps(report, indent=2) + "\n")
	print(json.dumps({k: report[k] for k in ("triangle_total", "bounds", "deck_stand", "collision_parts", "driver_seat", "eye")}))


if __name__ == "__main__":
	main()
