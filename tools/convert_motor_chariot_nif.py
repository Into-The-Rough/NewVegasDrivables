#!/usr/bin/env python3
"""Split the Dry Wells motor chariot kitbash into Drivables bone groups.

The source is a finished FNV NIF: two vanilla motorcycles side by side, a brahmin
cart behind them, a wooden yoke frame, a front rail and two hood ornaments. It is
authored -X forward, so the output is yawed 180 degrees to the Drivables +X
convention and written as one OBJ object per (bone, material) group.

The vanilla motorcycle mesh is a parked prop: its front assembly is modelled
turned about a raked axis and its rear wheel exists only below the fender. The
fork, bars and lamp are straightened here and both wheels are replaced with the
Drivables motorcycle's complete wheels scaled to the vanilla axle heights.
"""

import argparse
import json
import math
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat


ROOT = Path(__file__).resolve().parents[1]
MOTORCYCLE_ONEBODY = ROOT / "mod/meshes/drivables/motorcycle/motorcycle_onebody.nif"
MOTO_WHEELS = {"WheelF": "Moto_Wheel_Front_", "WheelR": "Moto_Wheel_Rear_"}
GROUND_LIFT = 0.18
SOURCE_SHAPES = {
	"Cart02_Lo": ("Body", "cart"),
	"BezierCurve": ("Body", "wood"),
	"BrahminSkull:0": ("Body", "skull"),
	"CookingBrahmin": ("Body", "brahmin"),
	"NVUtlCatRailing04:6": ("Body", "rail"),
	"Motorcycle01:23": ("bike", "motorcycle"),
	"Motorcycle01:23.001": ("bike", "motorcycle"),
	"Lights": ("Body", "cart"),
	"Tires": ("tyres", "tyres"),
}
SOURCE_TEXTURES = {
	"motorcycle": ("textures\\vehicles\\motorcycle01.dds",
		"textures\\vehicles\\motorcycle01_n.dds"),
	"skull": ("textures\\clutter\\skeleton\\brahminskeleton.dds",
		"textures\\clutter\\skeleton\\brahminskeleton_n.dds"),
	"brahmin": ("textures\\creatures\\brahmin\\brahmin.dds",
		"textures\\creatures\\brahmin\\brahmin_n.dds"),
	"rail": ("textures\\dungeons\\utility\\utilitywalkways01.dds",
		"textures\\dungeons\\utility\\utilitywalkways01_n.dds"),
	"wood": ("textures\\architecture\\wasteland\\nvjacobstownwall.dds",
		"textures\\drivables\\motor_chariot_wood_n.dds"),
	"cart": ("textures\\drivables\\motor_chariot_cart_d.dds",
		"textures\\drivables\\motor_chariot_cart_n.dds"),
	"tyres": ("textures\\drivables\\motor_chariot_tyres_d.dds",
		"textures\\drivables\\motor_chariot_tyres_n.dds"),
	"moto": ("textures\\drivables\\motorcycle\\fallout_moto_d.dds",
		"textures\\drivables\\motorcycle\\fallout_moto_n.dds"),
}
STEER_MIN_X = -30.0
STEER_MIN_Z = 35.0
STEER_PAIR_VERTICES = (145, 72, 32)	#fork legs, bar grips, mirrors
STEER_RESIDUAL_LIMIT = 10.0
RIDER_SOURCE_X = 185.0
#standing driver: knees braced on the deck, hands holding the rein loops above the rail.
#foot targets are toe positions, the vanilla toe sits 12.7 ahead of the ankle
STAND_X = -186.0
PELVIS_ABOVE_DECK = 53.5
FOOT_SIDE = 15.0
FOOT_FORWARD = 11.0
FOOT_STAGGER = 3.0
GRIP_X = -163.0
GRIP_SIDE = 20.0
GRIP_Z = 108.0
REIN_RING_GAP = 2.0
REIN_LOOP_X = -158.5	#loop rings hang behind the rail's rear face


def parse_args():
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--report", required=True)
	parser.add_argument("--motorcycle", default=str(MOTORCYCLE_ONEBODY))
	return parser.parse_args()


def load(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.read(stream)
	return data


def world_geometry(shape, root):
	transform = shape.get_transform(root)
	rotation = transform.get_matrix_33()
	positions = np.array([[(v * transform).x, (v * transform).y, (v * transform).z]
		for v in shape.data.vertices], dtype=float)
	normals = np.array([[(n * rotation).x, (n * rotation).y, (n * rotation).z]
		for n in shape.data.normals], dtype=float)
	lengths = np.linalg.norm(normals, axis=1)
	lengths[lengths == 0] = 1.0
	normals /= lengths[:, None]
	uvs = np.array([[uv.u, uv.v] for uv in shape.data.uv_sets[0]], dtype=float)
	triangles = [tuple(int(index) for index in triangle)
		for triangle in shape.data.get_triangles()]
	return positions, normals, uvs, triangles


def welded_components(positions, triangles):
	keys = {}
	remap = []
	for point in positions:
		key = tuple(round(float(value), 4) for value in point)
		remap.append(keys.setdefault(key, len(keys)))
	parent = list(range(len(keys)))

	def find(index):
		while parent[index] != index:
			parent[index] = parent[parent[index]]
			index = parent[index]
		return index

	for a, b, c in triangles:
		for left, right in ((remap[a], remap[b]), (remap[b], remap[c])):
			ra, rb = find(left), find(right)
			if ra != rb:
				parent[ra] = rb
	groups = {}
	for face_index, triangle in enumerate(triangles):
		groups.setdefault(find(remap[triangle[0]]), []).append(face_index)
	components = []
	for faces in groups.values():
		used = sorted({index for face in faces for index in triangles[face]})
		points = positions[used]
		components.append({
			"faces": faces,
			"vertices": len(used),
			"minimum": points.min(axis=0),
			"maximum": points.max(axis=0),
			"centre": (points.min(axis=0) + points.max(axis=0)) * 0.5,
		})
	components.sort(key=lambda item: (-item["vertices"], tuple(item["minimum"])))
	return components


def used_indices(items, triangles):
	return sorted({index for item in items for face in item["faces"] for index in triangles[face]})


def fit_circle(points):
	x, z = points[:, 0], points[:, 2]
	matrix = np.c_[2 * x, 2 * z, np.ones_like(x)]
	solution = np.linalg.lstsq(matrix, x * x + z * z, rcond=None)[0]
	centre = np.array([solution[0], solution[1]])
	distance = np.hypot(x - centre[0], z - centre[1])
	outer = distance > distance.max() * 0.9
	solution = np.linalg.lstsq(matrix[outer], (x * x + z * z)[outer], rcond=None)[0]
	centre = np.array([solution[0], solution[1]])
	return centre, math.sqrt(solution[2] + centre.dot(centre))


def axis_rotation(axis, angle):
	axis = axis / np.linalg.norm(axis)
	k = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
	return np.eye(3) + math.sin(angle) * k + (1 - math.cos(angle)) * k @ k


def straighten_steer(steer, positions, normals, triangles, pivot):
	"""Rotate the turned front assembly about an axis through the front axle until
	its fork legs, grips and mirrors sit mirror-symmetric about the bike line."""
	pairs = []
	for count in STEER_PAIR_VERTICES:
		parts = sorted([item for item in steer if item["vertices"] == count],
			key=lambda item: item["centre"][1])
		if len(parts) != 2:
			raise RuntimeError(f"steer assembly has {len(parts)} parts of {count} vertices, expected 2")
		pairs.append(tuple(positions[used_indices([item], triangles)].mean(axis=0) for item in parts))

	def cost(rotation):
		total = 0.0
		for a, b in pairs:
			a2 = (a - pivot) @ rotation.T + pivot
			b2 = (b - pivot) @ rotation.T + pivot
			total += (a2[0] - b2[0]) ** 2 + (a2[2] - b2[2]) ** 2 + (a2[1] + b2[1] - 2 * pivot[1]) ** 2
		return total

	best = None
	for rake in np.radians(np.arange(0.0, 70.0, 0.5)):
		axis = np.array([math.sin(rake), 0.0, math.cos(rake)])
		for angle in np.radians(np.arange(-45.0, 45.0, 0.25)):
			value = cost(axis_rotation(axis, angle))
			if best is None or value < best[0]:
				best = (value, rake, angle)
	residual, rake, angle = best
	if residual > STEER_RESIDUAL_LIMIT:
		raise RuntimeError(f"steer assembly did not straighten, residual {residual:.2f}")
	rotation = axis_rotation(np.array([math.sin(rake), 0.0, math.cos(rake)]), angle)
	indices = used_indices(steer, triangles)
	positions[indices] = (positions[indices] - pivot) @ rotation.T + pivot
	normals[indices] = normals[indices] @ rotation.T
	legs = sorted([item for item in steer if item["vertices"] == STEER_PAIR_VERTICES[0]],
		key=lambda item: item["centre"][1])
	directions = []
	for item in legs:
		points = positions[used_indices([item], triangles)]
		direction = np.linalg.svd(points - points.mean(axis=0))[2][0]
		directions.append(direction if direction[2] > 0 else -direction)
	direction = np.mean(directions, axis=0)
	direction /= np.linalg.norm(direction)
	point = np.mean([positions[used_indices([item], triangles)].mean(axis=0) for item in legs], axis=0)
	return {
		"residual": float(residual),
		"fix_rake_deg": float(math.degrees(rake)),
		"fix_angle_deg": float(math.degrees(angle)),
		"axis_point": point.tolist(),
		"axis_direction": direction.tolist(),
		"rake_deg": float(math.degrees(math.acos(min(1.0, direction[2])))),
	}


def classify_bike(components, positions, normals, triangles):
	wheels = [item for item in components
		if item["vertices"] > 250 and item["maximum"][2] - item["minimum"][2] < 60
		and 50 < item["maximum"][0] - item["minimum"][0] < 70]
	front = [item for item in wheels if item["centre"][0] < 0]
	rear = [item for item in wheels if item["centre"][0] > 0]
	if len(front) != 1 or len(rear) != 1:
		raise RuntimeError("bike wheel components changed")
	hub = [item for item in components if item["vertices"] < 60
		and abs(item["centre"][0] - front[0]["centre"][0]) < 2.0
		and abs(item["centre"][2] - front[0]["centre"][2]) < 2.0]
	if len(hub) != 1:
		raise RuntimeError("bike front hub component changed")
	steer = [item for item in components
		if item not in wheels and item not in hub
		and item["centre"][0] < STEER_MIN_X and item["centre"][2] > STEER_MIN_Z]
	if len(steer) != 9:
		raise RuntimeError(f"bike steering assembly has {len(steer)} parts, expected 9")
	body = [item for item in components
		if item not in wheels and item not in hub and item not in steer]
	front_points = positions[used_indices(front, triangles)]
	rear_points = positions[used_indices(rear, triangles)]
	front_centre, _ = fit_circle(front_points)
	rear_centre, rear_radius = fit_circle(rear_points)
	#the hub sits on the true axle, the turned tyre only approximates it
	hub_points = positions[used_indices(hub, triangles)]
	front_axle = np.array([float(front_centre[0]), float(hub_points[:, 1].mean()),
		float(front_centre[1])])
	steer_axis = straighten_steer(steer, positions, normals, triangles, front_axle)
	return {
		"Steer": steer,
		"Body": body,
		"front_centre": front_axle.tolist(),
		"front_ground": float(front_points[:, 2].min()),
		"rear_centre": [float(rear_centre[0]), float(rear_points[:, 1].mean()),
			float(rear_centre[1])],
		"rear_radius": float(rear_radius),
		"rear_ground": float(rear_points[:, 2].min()),
		"steer_axis": steer_axis,
	}


def classify_tyres(components, positions, triangles):
	if len(components) != 3:
		raise RuntimeError("cart tyre shape changed")
	road = [item for item in components if item["centre"][2] < 40]
	spare = [item for item in components if item["centre"][2] >= 40]
	if len(road) != 2 or len(spare) != 1:
		raise RuntimeError("cart road tyres changed")
	result = {"Body": spare}
	for item in road:
		points = positions[used_indices([item], triangles)]
		centre, radius = fit_circle(points)
		side = "L" if item["centre"][1] < 0 else "R"
		result[f"WheelR2{side}"] = [item]
		result[f"R2{side}_centre"] = [float(centre[0]), float(points[:, 1].mean()),
			float(centre[1])]
		result[f"R2{side}_radius"] = float(radius)
		result[f"R2{side}_ground"] = float(points[:, 2].min())
	return result


def deck_height(components, positions, triangles):
	points = positions[used_indices([components[0]], triangles)]
	region = points[(np.abs(points[:, 1]) < 45)
		& (points[:, 0] > RIDER_SOURCE_X - 20) & (points[:, 0] < RIDER_SOURCE_X + 20)]
	values, counts = np.unique(np.round(region[:, 2], 1), return_counts=True)
	low = values < 35
	return float(values[low][np.argmax(counts[low])])


def motorcycle_wheels(path):
	"""Drivables motorcycle wheels in +X forward space, centred on their own axle."""
	data = load(path)
	root = data.roots[0]
	shapes = {shape.name.decode(): shape for shape in root.tree()
		if isinstance(shape, NifFormat.NiTriShape) and shape.name.decode() in MOTO_WHEELS.values()}
	if set(shapes) != set(MOTO_WHEELS.values()):
		raise RuntimeError("motorcycle one-body no longer carries both wheel shapes")
	result = {}
	for key, name in MOTO_WHEELS.items():
		positions, normals, uvs, triangles = world_geometry(shapes[name], root)
		centre, _ = fit_circle(positions)
		lateral = (positions[:, 1].min() + positions[:, 1].max()) * 0.5
		positions = positions - np.array([centre[0], lateral, centre[1]])
		#the tread's outermost point sets the radius so the scaled tyre bottoms out at the ground
		radius = float(np.hypot(positions[:, 0], positions[:, 2]).max())
		result[key] = {"positions": positions, "normals": normals, "uvs": uvs,
			"triangles": triangles, "radius": radius,
			"width": float(positions[:, 1].max() - positions[:, 1].min())}
	return result


def to_game(point):
	return (-point[0], -point[1], point[2] - GROUND_LIFT)


def from_game(point):
	return (-point[0], -point[1], point[2] + GROUND_LIFT)


#a pulled rein draws the hand back, up and out, the slack hand eases forward
PULL_BACK = 3.0
PULL_UP = 5.0
PULL_OUT = 1.5
SLACK_FORWARD = 1.0
SLACK_DOWN = 1.0


def rider_targets(deck, pull=None):
	targets = {
		"pelvis": [STAND_X, 0.0, deck + PELVIS_ABOVE_DECK],
		"grip_l": [GRIP_X, GRIP_SIDE, GRIP_Z],
		"grip_r": [GRIP_X, -GRIP_SIDE, GRIP_Z],
		"foot_l": [STAND_X + FOOT_FORWARD + FOOT_STAGGER, FOOT_SIDE, deck],
		"foot_r": [STAND_X + FOOT_FORWARD - FOOT_STAGGER, -FOOT_SIDE, deck],
	}
	if pull:
		pulled, slack = ("grip_l", "grip_r") if pull == "left" else ("grip_r", "grip_l")
		out = 1.0 if pull == "left" else -1.0
		targets[pulled] = [targets[pulled][0] - PULL_BACK, targets[pulled][1] + out * PULL_OUT,
			targets[pulled][2] + PULL_UP]
		targets[slack] = [targets[slack][0] + SLACK_FORWARD, targets[slack][1],
			targets[slack][2] - SLACK_DOWN]
	return targets


def rotation_between(source, target):
	source = source / np.linalg.norm(source)
	target = target / np.linalg.norm(target)
	axis = np.cross(source, target)
	sine = np.linalg.norm(axis)
	cosine = float(np.dot(source, target))
	if sine < 1e-6:
		return np.eye(3) if cosine > 0 else -np.eye(3)
	return axis_rotation(axis, math.atan2(sine, cosine))


def hold_reins(positions, normals, targets):
	"""The reins are hairpin loops hung over the front rail. Each loop's rings behind
	the rail are re-laid on a V from the rail crossings up into the driver's fist."""
	game = np.array([to_game(point) for point in positions])
	game_normals = normals * np.array([-1.0, -1.0, 1.0])
	rings = []
	current = [0]
	for index in range(1, len(game)):
		if np.linalg.norm(game[index] - game[current].mean(axis=0)) > REIN_RING_GAP:
			rings.append(current)
			current = [index]
		else:
			current.append(index)
	rings.append(current)
	centres = np.array([game[ring].mean(axis=0) for ring in rings])
	behind = [k for k, centre in enumerate(centres) if centre[0] < REIN_LOOP_X]
	loops = []
	for k in behind:
		if loops and k == loops[-1][-1] + 1:
			loops[-1].append(k)
		else:
			loops.append([k])
	if len(loops) != 2 or any(len(loop) < 3 for loop in loops):
		raise RuntimeError(f"rein loops changed: {loops}")
	report = {}
	for loop in loops:
		first, last = loop[0] - 1, loop[-1] + 1
		if first < 0 or last >= len(rings):
			raise RuntimeError("rein loop has no rail anchors")
		start, end = centres[first], centres[last]
		side = "grip_l" if (start[1] + end[1]) > 0 else "grip_r"
		apex = np.array(targets[side], dtype=float)
		count = len(loop) + 1
		for step, k in enumerate(loop, start=1):
			t = step / count
			if t <= 0.5:
				centre = start + (apex - start) * (t / 0.5)
				tangent = apex - start
			else:
				centre = apex + (end - apex) * ((t - 0.5) / 0.5)
				tangent = end - apex
			old_tangent = centres[min(k + 1, len(centres) - 1)] - centres[max(k - 1, 0)]
			rotation = rotation_between(old_tangent, tangent)
			ring = rings[k]
			offsets = game[ring] - centres[k]
			game[ring] = centre + offsets @ rotation.T
			game_normals[ring] = game_normals[ring] @ rotation.T
		report[side] = {"rings": len(loop), "rail_start": start.tolist(), "rail_end": end.tolist(),
			"apex": apex.tolist()}
	positions[:] = np.array([from_game(point) for point in game])
	normals[:] = game_normals * np.array([-1.0, -1.0, 1.0])
	return report


def as_is(point):
	return (point[0], point[1], point[2])


class ObjWriter:
	def __init__(self):
		self.lines = []
		self.vertex_base = 0
		self.objects = {}

	def add(self, name, material, positions, normals, uvs, faces, triangles, transform=to_game):
		used = sorted({index for face in faces for index in triangles[face]})
		remap = {old: new for new, old in enumerate(used)}
		self.lines.append(f"o {name}")
		self.lines.append(f"usemtl {material}")
		flip = -1.0 if transform is to_game else 1.0
		for index in used:
			x, y, z = transform(positions[index])
			self.lines.append(f"v {x:.6f} {y:.6f} {z:.6f}")
		for index in used:
			u, v = uvs[index]
			self.lines.append(f"vt {u:.6f} {1.0 - v:.6f}")
		for index in used:
			x, y, z = normals[index]
			self.lines.append(f"vn {flip * x:.6f} {flip * y:.6f} {z:.6f}")
		for face in faces:
			indices = [remap[index] + self.vertex_base + 1 for index in triangles[face]]
			self.lines.append("f " + " ".join(f"{i}/{i}/{i}" for i in indices))
		self.vertex_base += len(used)
		self.objects[name] = {"material": material, "vertices": len(used),
			"triangles": len(faces)}


def main():
	args = parse_args()
	data = load(args.input)
	root = data.roots[0]
	shapes = {shape.name.decode(): shape for shape in root.tree()
		if isinstance(shape, NifFormat.NiTriShape)}
	if set(shapes) != set(SOURCE_SHAPES):
		raise RuntimeError(f"source shapes changed: {sorted(shapes)}")
	donor_wheels = motorcycle_wheels(args.motorcycle)
	writer = ObjWriter()
	report = {"source": args.input, "motorcycle": args.motorcycle, "shapes": {},
		"bikes": {}, "materials": SOURCE_TEXTURES}
	bounds_min = np.array([math.inf] * 3)
	bounds_max = np.array([-math.inf] * 3)
	source_vertices = 0
	source_triangles = 0

	def extend_bounds(points):
		nonlocal bounds_min, bounds_max
		bounds_min = np.minimum(bounds_min, points.min(axis=0))
		bounds_max = np.maximum(bounds_max, points.max(axis=0))

	for name, (kind, material) in SOURCE_SHAPES.items():
		positions, normals, uvs, triangles = world_geometry(shapes[name], root)
		source_vertices += len(positions)
		source_triangles += len(triangles)
		components = welded_components(positions, triangles)
		report["shapes"][name] = {"vertices": len(positions), "triangles": len(triangles),
			"components": len(components)}
		if kind == "Body":
			if name == "Cart02_Lo":
				report["deck_source_z"] = deck_height(components, positions, triangles)
				deck = report["deck_source_z"] - GROUND_LIFT
				report["rider_targets"] = rider_targets(deck)
				report["rider_targets_left"] = rider_targets(deck, "left")
				report["rider_targets_right"] = rider_targets(deck, "right")
			if name == "BezierCurve":
				report["reins"] = hold_reins(positions, normals, report["rider_targets"])
			extend_bounds(np.array([to_game(point) for point in positions]))
			writer.add(f"Body_{material}_{len(writer.objects)}", material,
				positions, normals, uvs, list(range(len(triangles))), triangles)
			continue
		if kind == "bike":
			groups = classify_bike(components, positions, normals, triangles)
			side = "L" if positions[:, 1].mean() < 0 else "R"
			report["bikes"][side] = {key: value for key, value in groups.items()
				if key not in ("Steer", "Body")}
			for group, bone in (("Body", "Body"), ("Steer", f"SteerF{side}")):
				faces = sorted(face for item in groups[group] for face in item["faces"])
				extend_bounds(np.array([to_game(positions[index])
					for index in used_indices(groups[group], triangles)]))
				writer.add(f"{bone}_{material}_{side}", material,
					positions, normals, uvs, faces, triangles)
			for key, bone, centre_key in (("WheelF", f"WheelF{side}", "front_centre"),
					("WheelR", f"WheelR{side}", "rear_centre")):
				centre = np.array(to_game(groups[centre_key]))
				donor = donor_wheels[key]
				scale = centre[2] / donor["radius"]	#the tyre meets the ground under its axle
				points = donor["positions"] * scale + centre
				extend_bounds(points)
				writer.add(f"{bone}_moto_{side}", "moto", points, donor["normals"],
					donor["uvs"], list(range(len(donor["triangles"]))), donor["triangles"],
					transform=as_is)
				report["bikes"][side][f"{key}_donor"] = {"scale": float(scale),
					"radius": float(centre[2]), "width": float(donor["width"] * scale)}
			continue
		groups = classify_tyres(components, positions, triangles)
		report["cart_tyres"] = {key: value for key, value in groups.items()
			if not isinstance(value, list) or not value
			or not isinstance(value[0], dict)}
		for bone in ("Body", "WheelR2L", "WheelR2R"):
			faces = sorted(face for item in groups[bone] for face in item["faces"])
			extend_bounds(np.array([to_game(positions[index])
				for index in used_indices(groups[bone], triangles)]))
			writer.add(f"{bone}_{material}_cart", material,
				positions, normals, uvs, faces, triangles)
	wheels = {}
	steer_axes = {}
	for side in ("L", "R"):
		bike = report["bikes"][side]
		wheels[f"WheelF{side}"] = to_game(bike["front_centre"])
		wheels[f"WheelR{side}"] = to_game(bike["rear_centre"])
		wheels[f"WheelR2{side}"] = to_game(report["cart_tyres"][f"R2{side}_centre"])
		axis = bike["steer_axis"]
		direction = axis["axis_direction"]
		steer_axes[side] = {"point": list(to_game(axis["axis_point"])),
			"direction": [-direction[0], -direction[1], direction[2]],
			"rake_deg": axis["rake_deg"]}
	radii = {
		"front": float(wheels["WheelFL"][2]),
		"rear": float(wheels["WheelRL"][2]),
		"cart": float(np.mean([report["cart_tyres"][f"R2{side}_radius"] for side in "LR"])),
	}
	report.update({
		"source_vertices": source_vertices,
		"source_triangles": source_triangles,
		"output_triangles": sum(item["triangles"] for item in writer.objects.values()),
		"objects": writer.objects,
		"wheel_centres": {name: list(value) for name, value in wheels.items()},
		"wheel_radii": radii,
		"steer_axes": steer_axes,
		"rider": {"x": -RIDER_SOURCE_X, "y": 0.0,
			"deck_z": report["deck_source_z"] - GROUND_LIFT},
		"bounds": {"minimum": bounds_min.tolist(), "maximum": bounds_max.tolist()},
		"dimensions": (bounds_max - bounds_min).tolist(),
	})
	output = Path(args.output)
	output.parent.mkdir(parents=True, exist_ok=True)
	output.write_text("\n".join(writer.lines) + "\n", encoding="ascii")
	Path(args.report).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
	print(json.dumps({key: report[key] for key in
		("source_vertices", "source_triangles", "output_triangles", "wheel_centres",
			"wheel_radii", "steer_axes", "rider", "rider_targets", "reins", "bounds")}, indent=2))


if __name__ == "__main__":
	main()
