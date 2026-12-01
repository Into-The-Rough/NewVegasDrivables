#!/usr/bin/env python3
"""Offline check of each support-ride car's hull, wheels and travel against flat ground and the
stunt loops, using the same hull, axle and travel rules the support frame applies in game."""

import argparse
import ast
import json
import math
import re
import sys
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import loop_geometry

UNITS_PER_HAVOK = 7.0
GRAVITY = 9.81
#plan spacing of the underside samples, game units
GRID = 2.0
SLICE = 10.0
PROXY_LIMIT = 2.0
WHEEL_HEIGHT_LIMIT = 3.0
WHEEL_PLAN_LIMIT = 5.0
CLEARANCE_FLOOR = 1.0
POSE_STEP = 0.05
LOOPS = ("mega_loop", "mega_loop_big")
#entry speed for the loop check: the one that leaves this much load over the top
TOP_LOAD = 0.5
SURFACE_STEP = 5.0


def source_float(path, pattern):
	match = re.search(pattern, (ROOT / path).read_text(encoding="utf-8", errors="replace"))
	if not match:
		raise ValueError(f"{path}: {pattern} not found")
	return float(match.group(1))


def runtime_constants():
	"""the support frame's own numbers, read from its source so the check cannot drift"""
	return {
		"travelFloor": source_float("drivables/SupportRide.cpp", r"if \(travel\[w\] < ([\d.]+)f\)"),
		"rideFrequency": source_float("drivables/SupportRide.cpp", r"s_cfg\.rideFrequencyHz : ([\d.]+)f"),
		"capG": source_float("drivables/Config.h", r"float hkSuspCapG = ([\d.]+)f"),
		"supportForceCap": "if (axial > cap) axial = cap;" in
			(ROOT / "drivables/SupportRide.cpp").read_text(encoding="utf-8"),
		"levelUp": source_float("dynamics/SupportFrameCore.h", r"constexpr float kWorldLevelUp = ([\d.]+)f;"),
		"axles": {
			"front": source_float("drivables/HavokPhysics.cpp", r"s_cfg\.dynamicsFrontDistance : ([\d.]+)f"),
			"rear": source_float("drivables/HavokPhysics.cpp", r"s_cfg\.dynamicsRearDistance : ([\d.]+)f"),
			"probeHalf": source_float("drivables/HavokPhysics.cpp", r"s_cfg\.probeHalfWidth : ([\d.]+)f"),
		},
	}


def config_defaults():
	"""ini key to (field, default) for every key the checker reads, from Config.h and ConfigKeys.cpp"""
	header = (ROOT / "drivables/Config.h").read_text(encoding="utf-8", errors="replace")
	keys = (ROOT / "drivables/ConfigKeys.cpp").read_text(encoding="utf-8", errors="replace")
	defaults = {m.group(2): float(m.group(3)) for m in
		re.finditer(r"\b(float|UInt32|bool)\s+(\w+)\s*=\s*(-?[\d.]+)f?;", header)}
	fields = {}
	for match in re.finditer(r'key == "(\w+)"\) \{ c\.(\w+) = ', keys):
		fields.setdefault(match.group(1), match.group(2))
	return fields, defaults


def read_ini(path):
	sections, current = {}, None
	for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
		line = raw.strip()
		if not line or line.startswith(";"):
			continue
		if line.startswith("["):
			current = line[1:line.index("]")] if "]" in line else None
			if current is not None:
				sections.setdefault(current, {})
			continue
		if current is None or "=" not in line:
			continue
		key, value = line.split("=", 1)
		sections[current][key.strip()] = value.strip()
	return sections


def vehicle_config(keys, fields, defaults):
	wanted = {
		"front": "fDynamicsFrontDistance", "rear": "fDynamicsRearDistance", "half": "fDynamicsHalfTrack",
		"halfF": "fSuspensionHalfTrackF", "halfR": "fSuspensionHalfTrackR", "probeHalf": "fProbeHalfWidth",
		"travelF": "springTravelF", "travelR": "springTravelR", "steep": "fSupportSteepTravel",
		"frequency": "fRideFrequencyHz", "cg": "fDynamicsCGHeight", "mass": "fMass",
		"supportRide": "bSupportRide", "motorcycle": "bMotorcycle", "oneBody": "bOneBody", "capG": "fHkSuspCapG",
	}
	config = {}
	for name, key in wanted.items():
		field = fields.get(key)
		value = keys.get(key)
		if value is None:
			config[name] = defaults.get(field, 0.0) if field else 0.0
			continue
		try:
			config[name] = float(int(value, 0)) if key[0] == "b" else float(value)
		except ValueError:
			config[name] = float(value)
	return config


def manifest_models():
	manifest = json.loads((ROOT / "tools/esp_manifest.json").read_text(encoding="utf-8"))
	models = {}

	def walk(node):
		if isinstance(node, dict):
			form = node.get("form_id")
			if form:
				text = json.dumps(node)
				nif = re.search(r"([\w\\/ .-]+?\.nif)", text, re.I)
				edid = re.search(r'"EDID".*?"(?:value|text|data)": "([^"\\]+)', text)
				if nif and form not in models:
					models[form] = (nif.group(1).replace("\\\\", "\\"), edid.group(1) if edid else form)
			for value in node.values():
				walk(value)
		elif isinstance(node, list):
			for value in node:
				walk(value)

	walk(manifest)
	return models


def form_key(spec):
	plugin, _, local = spec.partition("|")
	if plugin.lower() != "new vegas drivables.esm" or not local:
		return None
	return "01" + local.strip().upper().rjust(6, "0")


def mat3(rotation):
	return np.array([[rotation.m_11, rotation.m_12, rotation.m_13],
		[rotation.m_21, rotation.m_22, rotation.m_23],
		[rotation.m_31, rotation.m_32, rotation.m_33]], dtype=float)


def quaternion(q):
	x, y, z, w = q.x, q.y, q.z, q.w
	return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
		[2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
		[2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]], dtype=float)


def walk_scene(root):
	"""(node, rotation, translation, scale, ancestor names) for every node, the root placed at
	the reference so its own transform is left out"""
	out = []

	def walk(node, rotation, translation, scale, names):
		names = names + [node.name.decode(errors="replace") if node.name else ""]
		out.append((node, rotation, translation, scale, names))
		for child in getattr(node, "children", []) or []:
			if child is None:
				continue
			local = np.array([child.translation.x, child.translation.y, child.translation.z])
			walk(child, rotation @ mat3(child.rotation), translation + scale * (rotation @ local),
				scale * child.scale, names)

	walk(root, np.eye(3), np.zeros(3), 1.0, [])
	return out


def hull_pieces(root, scene, notes):
	"""convex pieces in body space game units, as the drive body's own shape reads them"""
	owner = None
	for node, rotation, translation, scale, names in scene:
		if getattr(node, "collision_object", None):
			owner = (node, rotation, translation, scale)
			break
	if owner is None:
		raise ValueError("no collision object")
	node, rotation, translation, scale = owner
	body = node.collision_object.body
	if node is not root or not np.allclose(rotation, np.eye(3)) or np.linalg.norm(translation) > 1e-3:
		notes.append(f"collision sits on {node.name.decode()} away from the root")
	body_rotation, body_translation = np.eye(3), np.zeros(3)
	if hasattr(body, "translation"):
		body_rotation = quaternion(body.rotation)
		body_translation = np.array([body.translation.x, body.translation.y, body.translation.z]) * UNITS_PER_HAVOK
		if not np.allclose(body_rotation, np.eye(3), atol=1e-4) or np.linalg.norm(body_translation) > 1e-3:
			notes.append("rigid body carries its own transform")
	shape = body.shape
	children = list(shape.sub_shapes) if type(shape).__name__ == "bhkListShape" else [shape]
	pieces = []
	for child in children:
		kind = type(child).__name__
		if kind != "bhkConvexVerticesShape":
			raise ValueError(f"hull child is {kind}, geometry sampling is not implemented for it")
		vertices = np.array([[v.x, v.y, v.z] for v in child.vertices], dtype=float) * UNITS_PER_HAVOK
		planes = np.array([[n.x, n.y, n.z, n.w * UNITS_PER_HAVOK] for n in child.normals], dtype=float)
		if len(planes):
			planes[:, :3] /= np.linalg.norm(planes[:, :3], axis=1, keepdims=True)
		worst = (vertices @ planes[:, :3].T + planes[:, 3]).max() if len(planes) else math.inf
		if not len(planes) or worst > 0.5:
			from scipy.spatial import ConvexHull
			hull = ConvexHull(vertices)
			planes = np.array(hull.equations, dtype=float)
			notes.append("hull plane equations disagree with its vertices, rebuilt from them")
		pieces.append({"vertices": vertices, "planes": planes, "radius": child.radius * UNITS_PER_HAVOK,
			"centre": np.array([body.center.x, body.center.y, body.center.z]) * UNITS_PER_HAVOK})
	return pieces


def underside(pieces, xy, expanded):
	"""lowest hull height over each plan point, nan off the hull, and the slope of the face found there"""
	low = np.full(len(xy), np.inf)
	facing = np.zeros(len(xy))
	for piece in pieces:
		planes = piece["planes"]
		radius = piece["radius"] if expanded else 0.0
		n, d = planes[:, :3], planes[:, 3] - radius
		bound = -(d[None, :] + xy[:, :1] * n[None, :, 0] + xy[:, 1:2] * n[None, :, 1])
		down, up, side = n[:, 2] < -1e-4, n[:, 2] > 1e-4, np.abs(n[:, 2]) <= 1e-4
		lower = (bound[:, down] / n[down, 2]).max(axis=1)
		upper = (bound[:, up] / n[up, 2]).min(axis=1) if up.any() else np.full(len(xy), np.inf)
		inside = lower <= upper + 1e-6
		if side.any():
			inside &= (bound[:, side] >= -1e-6).all(axis=1)
		which = np.where(down)[0][(bound[:, down] / n[down, 2]).argmax(axis=1)]
		better = inside & (lower < low)
		low[better] = lower[better]
		facing[better] = -n[which[better], 2]
	low[~np.isfinite(low)] = np.nan
	return low, facing


def scene_vertices(scene, wheel_names):
	"""visible vertices in body space, and per wheel node its vertices and centre"""
	body, wheels = [], {}
	for node, rotation, translation, scale, names in scene:
		if not isinstance(node, (NifFormat.NiTriShape, NifFormat.NiTriStrips)) or node.data is None:
			continue
		if node.flags & 1 or not node.data.vertices:
			continue
		points = np.array([[v.x, v.y, v.z] for v in node.data.vertices], dtype=float)
		points = translation + scale * (points @ rotation.T)
		points = surface_points(points, node.data.get_triangles())
		wheel = next((name for name in names if name in wheel_names), None)
		if wheel:
			wheels.setdefault(wheel, []).append(points)
		elif not any(name.startswith("Steer") for name in names):
			body.append(points)
	centres = {}
	for node, rotation, translation, scale, names in scene:
		if names[-1] in wheel_names:
			centres[names[-1]] = translation
	body = np.vstack(body) if body else np.zeros((0, 3))
	return body, {name: (np.vstack(parts), centres.get(name)) for name, parts in wheels.items()}


def surface_points(vertices, triangles):
	"""vertices plus points over every triangle no more than SURFACE_STEP apart"""
	out = [vertices]
	for a, b, c in triangles:
		pa, pb, pc = vertices[a], vertices[b], vertices[c]
		edge = max(np.linalg.norm(pb - pa), np.linalg.norm(pc - pb), np.linalg.norm(pa - pc))
		n = int(math.ceil(edge / SURFACE_STEP))
		if n < 2:
			continue
		i, j = np.meshgrid(np.arange(n + 1), np.arange(n + 1), indexing="ij")
		keep = i + j <= n
		u, w = i[keep] / n, j[keep] / n
		out.append(pa + np.outer(u, pb - pa) + np.outer(w, pc - pa))
	return np.vstack(out)


def ramp_specs():
	"""the loop specs and constants straight from the ramp builder's source, without blender"""
	tree = ast.parse((ROOT / "tools/build_mega_ramps.py").read_text(encoding="utf-8"))
	names = {}
	for node in tree.body:
		if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
			try:
				names[node.targets[0].id] = eval(compile(ast.Expression(node.value), "ramps", "eval"),
					{"__builtins__": {}}, dict(names))
			except Exception:
				continue
	specs = {}
	for value in names.values():
		if isinstance(value, dict):
			specs.update({k: v for k, v in value.items() if isinstance(v, dict) and v.get("kind") == "loop"})
	return specs, names


def deck_profile(spec, names):
	"""the loop's centre line unrolled into its own riding plane: arc length, 2d points, the
	car-side normal and the real world up of the deck, in game units"""
	units, step = names["UNITS"], names["LOOP_STEP"]
	radius, transition, run = spec["radius"], spec["transition"], spec["run"]
	loop, _ = loop_geometry.loop_stations(radius, transition, spec["shift"], step)
	steps = round(run / step)
	#the run-ins are buried, the car rides the arena floor up to the loop's first station
	centre = [(0.0, run * i / steps, 0.0) for i in range(steps)]
	normals = [None] * steps
	for p, across, normal in loop:
		centre.append((p[0], p[1] + run, p[2]))
		normals.append(normal)
	x, y = centre[-1][0], centre[-1][1]
	centre += [(x, y + run * i / steps, 0.0) for i in range(1, steps + 1)]
	normals += [None] * steps
	centre = np.array(centre) * units
	count = len(centre)
	tangent = np.array([centre[min(i + 1, count - 1)] - centre[max(i - 1, 0)] for i in range(count)])
	tangent /= np.linalg.norm(tangent, axis=1, keepdims=True)
	for i in range(count):
		if normals[i] is None:
			across = np.array([1.0, 0, 0]) - tangent[i] * tangent[i][0]
			across /= np.linalg.norm(across)
			normals[i] = np.cross(across, tangent[i])
	normals = np.array(normals, dtype=float)
	along = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(centre, axis=0), axis=1))])
	curvature = np.zeros(count)
	for i in range(1, count - 1):
		turn = (tangent[i + 1] - tangent[i - 1]) / (along[i + 1] - along[i - 1])
		curvature[i] = turn @ normals[i]
	heading = math.atan2(tangent[0][2], math.hypot(tangent[0][0], tangent[0][1]))
	points = [np.array([0.0, centre[0][2]])]
	headings = [heading]
	for i in range(1, count):
		h = along[i] - along[i - 1]
		mid = heading + 0.5 * h * 0.5 * (curvature[i - 1] + curvature[i])
		points.append(points[-1] + h * np.array([math.cos(mid), math.sin(mid)]))
		heading += h * 0.5 * (curvature[i - 1] + curvature[i])
		headings.append(heading)
	points = np.array(points)
	headings = np.array(headings)
	side = np.stack([-np.sin(headings), np.cos(headings)], axis=1)
	return {"along": along, "points": points, "side": side, "up": normals[:, 2], "headings": headings,
		"curvature": curvature, "height": centre[:, 2]}


def point_at(along, points, s):
	i = int(np.clip(np.searchsorted(along, s) - 1, 0, len(along) - 2))
	t = (s - along[i]) / (along[i + 1] - along[i])
	return points[i] + (points[i + 1] - points[i]) * t, i


def loop_fit(profile, config, constants, deck, loaded):
	"""least clearance of the underside over every pose on the deck. loaded: each axle compressed
	by the load the deck puts on it at an entry speed leaving TOP_LOAD over the top, otherwise
	both axles at full travel. either way capped at the travel the support frame allows there"""
	along, points, side = deck["along"], deck["points"], deck["side"]
	front, rear = config["axleFront"], config["axleRear"]
	floor = constants["travelFloor"]
	full = (max(config["travelF"], floor), max(config["travelR"], floor))
	metres = deck["height"] / 70.0
	radius = 1.0 / deck["curvature"].max() / 70.0
	entry2 = TOP_LOAD * GRAVITY * radius + 2 * GRAVITY * (metres.max() - metres[0])
	speed2 = entry2 - 2 * GRAVITY * (metres - metres[0])
	load = speed2 * deck["curvature"] * 70.0 / GRAVITY + deck["up"]
	cap = config["capG"] if config["capG"] > 0.5 else constants["capG"]
	if config["supportRide"] and not constants["supportForceCap"]:
		cap = math.inf

	def compression(i, axle):
		travel = full[axle]
		if deck["up"][i] < constants["levelUp"] and config["steep"] > 0:
			travel = min(travel, config["steep"])
		if not loaded or load[i] >= cap:
			return travel
		#the production spring already supplies one g of preload at zero compression
		return min(travel, max(-2 * travel, (load[i] - 1.0) * config["compressionPerG"]))

	worst = {"clearance": math.inf}
	segment_a, segment_b = points[:-1], points[1:]
	segment_side = 0.5 * (side[:-1] + side[1:])
	s, end = along[0], along[-1]
	while s < end:
		rear_point, i = point_at(along, points, s)
		cf = cr = compression(i, 1)
		cf = compression(i, 0)
		found = None
		for _ in range(2):
			body_rear = np.array([-rear, cr])
			body_front = np.array([front, cf])
			span = np.linalg.norm(body_front - body_rear)
			j = i + 1
			while j < len(points) and np.linalg.norm(points[j] - rear_point) < span:
				j += 1
			if j >= len(points):
				break
			a, b = points[j - 1] - rear_point, points[j] - rear_point
			lo, hi = 0.0, 1.0
			for _ in range(30):
				mid = 0.5 * (lo + hi)
				if np.linalg.norm(a + (b - a) * mid) < span:
					lo = mid
				else:
					hi = mid
			found = (j, rear_point + a + (b - a) * lo, body_rear, body_front)
			cf = compression(j - 1, 0)
		if found is None:
			break
		j, front_point, body_rear, body_front = found
		world = front_point - rear_point
		body = body_front - body_rear
		angle = math.atan2(world[1], world[0]) - math.atan2(body[1], body[0])
		c, sn = math.cos(angle), math.sin(angle)
		local = profile - body_rear
		placed = rear_point + np.stack([local[:, 0] * c - local[:, 1] * sn, local[:, 0] * sn + local[:, 1] * c], axis=1)
		window = slice(max(0, i - 80), min(len(segment_a), j + 80))
		sa, sb, sd = segment_a[window], segment_b[window], segment_side[window]
		edge = sb - sa
		t = np.clip(((placed[:, None, :] - sa[None]) * edge[None]).sum(-1) / (edge * edge).sum(-1)[None], 0, 1)
		nearest = sa[None] + t[..., None] * edge[None]
		offset = placed[:, None, :] - nearest
		distance = np.linalg.norm(offset, axis=-1)
		pick = distance.argmin(axis=1)
		rows = np.arange(len(placed))
		signed = distance[rows, pick] * np.sign((offset[rows, pick] * sd[pick]).sum(-1))
		k = signed.argmin()
		if signed[k] < worst["clearance"]:
			worst = {"clearance": float(signed[k]), "x": float(profile[k][0]),
				"pitch": round(math.degrees(deck["headings"][i]) % 360, 1), "along": round(float(s) / 70.0, 2),
				"compression": [round(cf, 1), round(cr, 1)]}
		s += POSE_STEP * 70.0
	worst["entry"] = round(math.sqrt(entry2), 1)
	return worst


def check(section, keys, constants, fields, defaults, models, decks):
	config = vehicle_config(keys, fields, defaults)
	axles = constants["axles"]
	config["axleFront"] = config["front"] if config["front"] > 0.5 else axles["front"]
	config["axleRear"] = config["rear"] if config["rear"] > 0.5 else axles["rear"]
	half = config["half"] if config["half"] > 0.5 else (config["probeHalf"] if config["probeHalf"] > 0.5 else axles["probeHalf"])
	config["axleHalfF"] = config["halfF"] if config["halfF"] > 0 else half
	config["axleHalfR"] = config["halfR"] if config["halfR"] > 0 else half
	form = form_key(keys.get("sForm", ""))
	model = models.get(form)
	result = {"section": section, "notes": []}
	if not model:
		result["error"] = f"no model for {keys.get('sForm')}"
		return result
	path = ROOT / "mod/meshes" / model[0].replace("\\", "/")
	result["edid"], result["model"] = model[1], model[0]
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	root = data.roots[0]
	scene = walk_scene(root)
	notes = result["notes"]
	try:
		pieces = hull_pieces(root, scene, notes)
	except ValueError as error:
		result["error"] = str(error)
		return result
	vertices = np.vstack([p["vertices"] for p in pieces])
	radius = max(p["radius"] for p in pieces)
	low, high = vertices[:, 2].min(), vertices[:, 2].max()
	middle = 0.5 * (low + high)
	xs = np.arange(vertices[:, 0].min(), vertices[:, 0].max() + GRID, GRID)
	ys = np.arange(vertices[:, 1].min(), vertices[:, 1].max() + GRID, GRID)
	gx, gy = np.meshgrid(xs, ys, indexing="ij")
	xy = np.stack([gx.ravel(), gy.ravel()], axis=1)
	bottom, _ = underside(pieces, xy, True)
	on = np.isfinite(bottom)
	xy, bottom = xy[on], bottom[on]
	frequency = config["frequency"] if config["frequency"] > 0.05 else constants["rideFrequency"]
	compression_per_g = GRAVITY / (2 * math.pi * frequency) ** 2 * 70.0
	front, rear = config["axleFront"], config["axleRear"]
	floor = constants["travelFloor"]
	travelF, travelR = max(config["travelF"], floor), max(config["travelR"], floor)

	def ground(x, f, r):
		return r + (f - r) * (x + rear) / (front + rear)

	clear_rest = bottom
	clear_travel = bottom - ground(xy[:, 0], travelF, travelR)
	k = clear_rest.argmin()
	result["rest"] = {"clearance": round(float(clear_rest[k]), 1), "x": round(float(xy[k][0])), "compression": 0.0}
	k = clear_travel.argmin()
	result["travel"] = {"clearance": round(float(clear_travel[k]), 1), "x": round(float(xy[k][0])),
		"travel": [travelF, travelR]}
	columns = {}
	for (x, _), z in zip(xy, bottom):
		columns[x] = min(columns.get(x, math.inf), z)
	profile = np.array(sorted(columns.items()))
	result["loops"] = {}
	config["compressionPerG"] = compression_per_g
	for name, deck in decks.items():
		riding = loop_fit(profile, config, constants, deck, True)
		bottomed = loop_fit(profile, config, constants, deck, False)
		riding["clearance"] = round(riding["clearance"], 1)
		riding["fullTravel"] = round(bottomed["clearance"], 1)
		riding["fullTravelAt"] = {k: bottomed[k] for k in ("x", "pitch", "along")}
		result["loops"][name] = riding
	wheel_names = {name for _, _, _, _, names in scene for name in names[-1:] if re.fullmatch(r"Wheel(F|R|FL|FR|RL|RR|R\dL|R\dR)", name)}
	visible, wheels = scene_vertices(scene, wheel_names)
	def body_gap(x):
		"""how far the hull's lowest point sits under the visible body's in the slice round x"""
		hull_slice = bottom[np.abs(xy[:, 0] - x) <= SLICE / 2]
		body_slice = visible[np.abs(visible[:, 0] - x) <= SLICE / 2, 2] if len(visible) else []
		if not len(hull_slice) or not len(body_slice):
			return None
		return round(float(body_slice.min() - hull_slice.min()), 1)

	proxy = {"excess": None}
	for x in np.arange(xs[0], xs[-1] + SLICE, SLICE):
		gap = body_gap(x)
		if gap is not None and (proxy["excess"] is None or gap > proxy["excess"]):
			proxy = {"excess": gap, "x": round(float(x))}
	result["proxy"] = proxy
	result["travel"]["bodyGap"] = body_gap(result["travel"]["x"])
	for fit in result["loops"].values():
		fit["bodyGap"] = body_gap(fit["x"])
	#tandem axles share one probe at their middle, so wheels compare per end of the car
	result["wheels"] = {}
	for end, probe, halfTrack in (("front", front, config["axleHalfF"]), ("rear", -rear, config["axleHalfR"])):
		group = [(points, centre) for points, centre in wheels.values()
			if centre is not None and (centre[0] > 0) == (end == "front")]
		if not group:
			continue
		centres = np.array([centre for _, centre in group])
		entry = {"wheels": len(group), "bottom": round(float(min(p[:, 2].min() for p, _ in group)), 1),
			"dx": round(float(centres[:, 0].mean() - probe), 1)}
		if not config["motorcycle"]:
			entry["dy"] = round(float(np.abs(centres[:, 1]).mean() - halfTrack), 1)
		result["wheels"][end] = entry
	cg = config["cg"] if not config["motorcycle"] and config["cg"] > 5 else float(pieces[0]["centre"][2])
	result["cg"] = {"height": round(cg, 1), "authored": bool(not config["motorcycle"] and config["cg"] > 5),
		"span": [round(float(low), 1), round(float(high), 1)]}
	result["hull"] = {"pieces": len(pieces), "vertices": len(vertices), "radius": round(radius, 2),
		"length": [round(float(vertices[:, 0].min())), round(float(vertices[:, 0].max()))],
		"bottom": round(float(np.nanmin(bottom)), 1), "middle": round(float(middle), 1)}
	result["config"] = {k: config[k] for k in ("axleFront", "axleRear", "axleHalfF", "axleHalfR", "travelF",
		"travelR", "steep", "mass")}
	result["config"]["frequency"] = frequency
	return result


def gap_note(entry):
	gap = entry.get("bodyGap")
	if gap is None or gap <= PROXY_LIMIT:
		return ""
	return f" (hull {gap} u under the visible body there)"


def verdicts(result):
	flags = []
	if "error" in result:
		return [("fail", result["error"])]
	if result["rest"]["clearance"] < CLEARANCE_FLOOR:
		flags.append(("fail", f"rest clearance {result['rest']['clearance']} at x {result['rest']['x']}"))
	if result["travel"]["clearance"] < 0:
		flags.append(("fail", f"full travel puts the hull {-result['travel']['clearance']} u through flat ground at x {result['travel']['x']}{gap_note(result['travel'])}"))
	elif result["travel"]["clearance"] < CLEARANCE_FLOOR:
		flags.append(("warn", f"full travel leaves {result['travel']['clearance']} u under the hull"))
	for name, fit in result["loops"].items():
		if fit["clearance"] < 0:
			flags.append(("fail", f"{name}: the underside needs {-fit['clearance']} u more room at x {fit['x']:.0f}, deck pitch {fit['pitch']}, hull contact required{gap_note(fit)}"))
		elif fit["clearance"] < CLEARANCE_FLOOR:
			flags.append(("warn", f"{name}: {fit['clearance']} u at x {fit['x']:.0f}"))
	if result["proxy"]["excess"] is not None and result["proxy"]["excess"] > PROXY_LIMIT:
		flags.append(("warn", f"hull {result['proxy']['excess']} u under the visible body at x {result['proxy']['x']}"))
	for name, wheel in result["wheels"].items():
		if abs(wheel["bottom"]) > WHEEL_HEIGHT_LIMIT:
			flags.append(("warn", f"{name} wheel bottoms {wheel['bottom']} u off the origin height"))
		if abs(wheel["dx"]) > WHEEL_PLAN_LIMIT or abs(wheel.get("dy", 0)) > WHEEL_PLAN_LIMIT:
			flags.append(("warn", f"{name} wheels {wheel['dx']}/{wheel.get('dy', 0)} u from their probe"))
	cg = result["cg"]
	if not cg["span"][0] <= cg["height"] <= cg["span"][1]:
		flags.append(("warn", f"centre of mass {cg['height']} outside the hull {cg['span']}"))
	return flags


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--ini", type=Path, default=ROOT / "config/NewVegasDrivables.ini")
	parser.add_argument("--all", action="store_true", help="every one-body vehicle, not only bSupportRide=1")
	parser.add_argument("--vehicle", action="append", default=[], help="section name, repeatable")
	parser.add_argument("--json", type=Path)
	parser.add_argument("--steep-travel", type=float, help="what-if fSupportSteepTravel for cars that leave it unset")
	args = parser.parse_args()
	constants = runtime_constants()
	fields, defaults = config_defaults()
	models = manifest_models()
	sections = read_ini(args.ini)
	specs, names = ramp_specs()
	decks = {name: deck_profile(specs[name], names) for name in LOOPS}
	chosen = []
	for section, keys in sections.items():
		if not section.startswith("Vehicle") or "sForm" not in keys:
			continue
		if args.vehicle:
			if section in args.vehicle:
				chosen.append(section)
		elif args.all and keys.get("bOneBody", "0") not in ("0", ""):
			chosen.append(section)
		elif keys.get("bSupportRide", "0") not in ("0", ""):
			chosen.append(section)
	results = []
	failed = False
	for section in chosen:
		keys = dict(sections[section])
		if args.steep_travel and "fSupportSteepTravel" not in keys:
			keys["fSupportSteepTravel"] = str(args.steep_travel)
		result = check(section, keys, constants, fields, defaults, models, decks)
		result["flags"] = verdicts(result)
		failed |= any(level == "fail" for level, _ in result["flags"])
		results.append(result)
		name = result.get("edid", section)
		if "error" in result:
			print(f"{name:18} ERROR {result['error']}")
			continue
		loops = " ".join(f"{fit['clearance']:6.1f}/{fit['fullTravel']:6.1f}" for fit in result["loops"].values())
		print(f"{name:18} rest {result['rest']['clearance']:6.1f} travel {result['travel']['clearance']:6.1f} "
			f"loops {loops} proxy {result['proxy']['excess']}")
		for level, text in result["flags"]:
			print(f"    {level}: {text}")
	if args.json:
		args.json.write_text(json.dumps({"constants": constants, "results": results}, indent=1), encoding="utf-8")
	return 1 if failed else 0


if __name__ == "__main__":
	sys.exit(main())
