"""Builds an invisible physics proxy NIF for havok-driven vehicles.

The proxy is the hulk NIF with every visual stripped and the collision replaced by a
chassis-only convex hull. A compound belly uses two convex wedges under one bhkListShape so
the middle can clear ridges without sacrificing the upper body collision. Quality is CRITICAL
for full continuous collision at speed. Mass and inertia are authored from the vehicle's fMass.

Hull sources: a k*SupportHull array from drivables/ParkedVehicles.cpp, or --box to derive corners from the
hulk's own box collision (rustycar and highwayman have no support arrays).

	python3 tools/build_phys_proxy.py truck_flatbed --hull kTruckFlatbedSupportHull --mass 6000 --clip 37
"""

import argparse
import os
import re
import sys

#pyffi writes its string table through set(), so pin hashing before the schema loads
if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

import numpy as np
from scipy.spatial import ConvexHull
from pyffi.formats.nif import NifFormat

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, "drivables", "ParkedVehicles.cpp")
UNITS_PER_HAVOK = 7.0
#the engine streams this byte raw into havok, where 3 = BOX_INERTIA born dynamic
#and 4 (nif.xml's "MO_SYS_BOX_INERTIA") is actually KEYFRAMED, spawn frozen
MO_SYS_BOX_INERTIA = 3
MO_QUAL_CRITICAL = 5
LAYER_STATIC = 1


def support_points(symbol):
	text = open(SOURCE, encoding="utf-8", errors="replace").read()
	m = re.search(re.escape(symbol) + r"\[\] = \{(.*?)\};", text, re.S)
	if not m:
		sys.exit("support hull %s not found in drivables/ParkedVehicles.cpp" % symbol)
	rows = re.findall(r"\{\s*(-?[\d.]+)f?,\s*(-?[\d.]+)f?,\s*(-?[\d.]+)f?\s*\}", m.group(1))
	return np.array([[float(a), float(b), float(c)] for a, b, c in rows])


def quat_to_mat(w, x, y, z):
	return np.array([
		[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
		[2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
		[2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def box_points(body):
	shape = body.shape
	name = type(shape).__name__
	if name == "bhkConvexTransformShape" or name == "bhkTransformShape":
		shape = shape.shape
		name = type(shape).__name__
	if name != "bhkBoxShape":
		sys.exit("--box needs a bhkBoxShape, hulk has " + name)
	d = shape.dimensions
	corners = np.array([[sx * d.x, sy * d.y, sz * d.z]
		for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)])
	rot = quat_to_mat(body.rotation.w, body.rotation.x, body.rotation.y, body.rotation.z)
	trans = np.array([body.translation.x, body.translation.y, body.translation.z])
	return (corners @ rot.T + trans) * UNITS_PER_HAVOK


def report_points(target):
	import json
	path = os.path.join(ROOT, "assets", "work", target, "build_report.json")
	hull = json.load(open(path))["support_hull"]
	return np.array(hull, dtype=float)


def convex_shape(points, material):
	hull = ConvexHull(points)
	verts = np.asarray(points[hull.vertices] / UNITS_PER_HAVOK, dtype=np.float32)
	verts = verts[np.lexsort((verts[:, 2], verts[:, 1], verts[:, 0]))]
	planes = hull.equations.copy()
	planes[:, 3] /= UNITS_PER_HAVOK
	planes = np.asarray(planes, dtype=np.float32)
	planes = planes[np.lexsort((planes[:, 3], planes[:, 2], planes[:, 1], planes[:, 0]))]
	shape = NifFormat.bhkConvexVerticesShape()
	shape.material.material = material
	shape.radius = 0.05
	shape.num_vertices = len(verts)
	shape.vertices.update_size()
	for slot, v in zip(shape.vertices, verts):
		slot.x, slot.y, slot.z, slot.w = float(v[0]), float(v[1]), float(v[2]), 0.0
	shape.num_normals = len(planes)
	shape.normals.update_size()
	for slot, p in zip(shape.normals, planes):
		slot.x, slot.y, slot.z, slot.w = float(p[0]), float(p[1]), float(p[2]), float(p[3])
	return shape, verts, len(planes)


def belt_run(target):
	"""lower convex chain of the track loop in the side view, as (x, z) rows from tail to nose"""
	import json
	path = os.path.join(ROOT, "assets", "work", target, "build_report.json")
	belts = json.load(open(path)).get("belts")
	if not belts:
		sys.exit("--track-floor needs belt frames in the build report of " + target)
	links = sorted({(round(frame[3], 3), round(frame[11], 3)) for belt in belts.values() for frame in belt["frames"]})
	chain = []
	for x, z in links:
		while len(chain) > 1 and ((chain[-1][0] - chain[-2][0]) * (z - chain[-2][1])
				- (chain[-1][1] - chain[-2][1]) * (x - chain[-2][0])) <= 0:
			chain.pop()
		chain.append((x, z))
	if len(chain) < 3:
		sys.exit("track loop of %s has no lower run" % target)
	return np.array(chain)


def track_floor_points(points, clip, run):
	"""a tracked hull's points lifted clear of what its tracks roll over: the belly height along the ground run, the belt's rise to the sprocket and idler beyond it"""
	if clip <= 0:
		sys.exit("--track-floor needs the belly height as --clip")
	def floor(x):
		return np.maximum(clip, np.interp(x, run[:, 0], run[:, 1]))
	pts = points.copy()
	pts[:, 2] = np.maximum(pts[:, 2], floor(pts[:, 0]))
	#the profile's own corners, or the hull would bridge the belly between its lifted ends
	stations = [x for x, z in run if z > clip]
	for (x0, z0), (x1, z1) in zip(run[:-1], run[1:]):
		if (z0 - clip) * (z1 - clip) < 0:
			stations.append(x0 + (x1 - x0) * (clip - z0) / (z1 - z0))
	low = points[points[:, 2] <= points[:, 2].min() + 0.35 * np.ptp(points[:, 2])]
	sides = (low[:, 1].min(), low[:, 1].max())
	profile = [[x, y, float(floor(x))] for x in stations for y in sides]
	return np.vstack([pts, np.array(profile)]), floor


def set_mass_properties(body, verts, mass):
	centroid = (verts.min(axis=0) + verts.max(axis=0)) * 0.5
	body.center.x, body.center.y, body.center.z = [float(c) for c in centroid]
	x, y, z = [float(s) for s in verts.max(axis=0) - verts.min(axis=0)]
	i = body.inertia
	i.m_11 = mass / 12.0 * (y * y + z * z)
	i.m_22 = mass / 12.0 * (x * x + z * z)
	i.m_33 = mass / 12.0 * (x * x + y * y)
	for f in ("m_12", "m_13", "m_14", "m_21", "m_23", "m_24", "m_31", "m_32", "m_34"):
		setattr(i, f, 0.0)
	body.mass = mass
	return x, y, z


def compound_belly_points(points, clip, belly, end_bevel, end_floor):
	low = points.min(axis=0)
	high = points.max(axis=0)
	if not low[0] < 0 < high[0]:
		sys.exit("compound belly needs the body origin between its x bounds")
	if belly <= clip:
		sys.exit("--compound-belly must be above --clip")
	if belly >= high[2] - 8:
		sys.exit("--compound-belly leaves no upper body")
	#a long overhang lifts toward the bumper, so the floor leaves the clip further in
	bevel = max(0.0, min(end_bevel, (high[0] - low[0]) * (0.25 if end_floor > clip else 0.15)))
	y0, y1 = low[1], high[1]
	z1 = high[2]
	front_low = high[0] - bevel
	rear_low = low[0] + bevel
	front_end = ((high[0], end_floor),) if end_floor > clip else ()
	rear_end = ((low[0], end_floor),) if end_floor > clip else ()
	front = np.array([[x, y, z] for y in (y0, y1)
		for x, z in ((0.0, belly), (0.0, z1), (front_low, clip), (high[0], z1)) + front_end])
	rear = np.array([[x, y, z] for y in (y0, y1)
		for x, z in ((low[0], z1), (rear_low, clip), (0.0, belly), (0.0, z1)) + rear_end])
	return [rear, front]


def validate_written(path, mass, clip, compound_belly, static_layer):
	check = NifFormat.Data()
	with open(path, "rb") as stream:
		check.read(stream)
	bodies = [block for root in check.roots for block in root.tree()
		if type(block).__name__.startswith("bhkRigidBody")]
	if len(bodies) != 1:
		sys.exit("proxy validation expected one rigid body, found %d" % len(bodies))
	body = bodies[0]
	if abs(body.mass - mass) > 0.01 or body.motion_system != MO_SYS_BOX_INERTIA \
		or body.quality_type != MO_QUAL_CRITICAL:
		sys.exit("proxy validation failed body mass, motion system, or quality")
	if static_layer and (body.havok_col_filter.layer != LAYER_STATIC
			or body.havok_col_filter_copy.layer != LAYER_STATIC):
		sys.exit("proxy validation expected static collision layer")
	if compound_belly > 0:
		if type(body.shape).__name__ != "bhkListShape" or body.shape.num_sub_shapes != 2:
			sys.exit("proxy validation expected a two-child bhkListShape")
		children = list(body.shape.sub_shapes)
		if any(type(child).__name__ != "bhkConvexVerticesShape" for child in children):
			sys.exit("proxy validation found a non-convex list child")
		points = [[v.x * UNITS_PER_HAVOK, v.y * UNITS_PER_HAVOK,
			v.z * UNITS_PER_HAVOK] for child in children for v in child.vertices]
		if abs(min(point[2] for point in points) - clip) > 0.05:
			sys.exit("proxy validation found the wrong floor clip")
		center_floor = min(point[2] for point in points if abs(point[0]) < 0.05)
		if abs(center_floor - compound_belly) > 0.05:
			sys.exit("proxy validation found the wrong belly height")
	shapes = list(body.shape.sub_shapes) if type(body.shape).__name__ == "bhkListShape" else [body.shape]
	for shape in shapes:
		if type(shape).__name__ != "bhkConvexVerticesShape":
			continue
		vertices = [(v.x, v.y, v.z) for v in shape.vertices]
		planes = [(n.x, n.y, n.z, n.w) for n in shape.normals]
		if vertices != sorted(vertices) or planes != sorted(planes):
			sys.exit("proxy validation found unsorted convex data")
		for nx, ny, nz, distance in planes:
			values = [nx * x + ny * y + nz * z + distance for x, y, z in vertices]
			if max(values) > 0.002 or min(abs(value) for value in values) > 0.002:
				sys.exit("proxy validation found a plane inconsistent with its vertices")


def build(target, symbol, use_box, use_report, mass, clip, compound_belly, end_bevel, end_floor,
		output, static_layer, track_floor=False):
	nif = os.path.join(ROOT, "mod", "meshes", "drivables", target)
	hulks = [f for f in os.listdir(nif) if f.endswith("hulk.nif")]
	if len(hulks) != 1:
		sys.exit("expected one hulk nif in %s, found %r" % (nif, hulks))
	src = os.path.join(nif, hulks[0])
	out = os.path.join(nif, output or target + "_physproxy.nif")

	data = NifFormat.Data()
	data.read(open(src, "rb"))
	replaced = 0
	for root in data.roots:
		body = None
		for block in root.tree():
			if type(block).__name__.startswith("bhkRigidBody"):
				body = block
		if not body:
			continue
		if use_report:
			pts = report_points(target)
		elif use_box:
			pts = box_points(body)
		else:
			pts = support_points(symbol)
		material = body.shape.material.material if hasattr(body.shape, "material") else 0
		if compound_belly > 0:
			pieces = compound_belly_points(pts, clip, compound_belly, end_bevel, end_floor)
			shape = NifFormat.bhkListShape()
			shape.material.material = material
			for i in range(6):
				shape.unknown_floats[i] = -0.0 if i in (2, 5) else 0.0
			verts = []
			face_count = 0
			for piece in pieces:
				child, child_verts, child_faces = convex_shape(piece, material)
				shape.add_shape(child)
				verts.append(child_verts)
				face_count += child_faces
			for i in range(shape.num_unknown_ints):
				shape.unknown_ints[i] = 0
			verts = np.vstack(verts)
		elif track_floor:
			pts, _ = track_floor_points(pts, clip, belt_run(target))
			shape, verts, face_count = convex_shape(pts, material)
		else:
			if clip > 0:
				pts = pts.copy()
				pts[:, 2] = np.maximum(pts[:, 2], clip)
			shape, verts, face_count = convex_shape(pts, material)
		body.shape = shape
		body.translation.x = body.translation.y = body.translation.z = 0.0
		body.rotation.w, body.rotation.x = 1.0, 0.0
		body.rotation.y = body.rotation.z = 0.0
		x, y, z = set_mass_properties(body, verts, mass)
		i = body.inertia
		if static_layer:
			body.havok_col_filter.layer = LAYER_STATIC
			body.havok_col_filter_copy.layer = LAYER_STATIC
		#the source hulks are static props, a fixed motion system means massInv 0 in game
		body.motion_system = MO_SYS_BOX_INERTIA
		#spawn collision-dead: the runtime clears this flag the instant it joins the
		#vehicle's collision group, closing the window where the authored group 0 lets
		#the hull eject out of the parked capsule (the mount kick)
		body.havok_col_filter.flags_and_part_number |= 0x40
		#inherited prop damping bleeds speed for nothing, the solver owns all losses
		body.linear_damping = 0.0
		body.angular_damping = 0.05
		body.quality_type = MO_QUAL_CRITICAL

		keep = []
		for child in root.children:
			if child and type(child).__name__ in ("NiTriShape", "NiTriStrips"):
				continue
			keep.append(child)
		root.num_children = len(keep)
		root.children.update_size()
		for slot in range(len(keep)):
			root.children[slot] = keep[slot]
		replaced += 1
		print("%s: %d pts -> %d verts %d faces%s, clip %.0f, span %.0fx%.0fx%.0f units, "
			"mass %.0f inertia %.0f/%.0f/%.0f motionsys %d quality %d" % (target, len(pts),
			len(verts), face_count, " compound" if compound_belly > 0 else "", clip,
			x * 7, y * 7, z * 7, mass, i.m_11, i.m_22, i.m_33,
			body.motion_system, body.quality_type))
	if not replaced:
		sys.exit("no rigid body in " + src)
	with open(out, "wb") as stream:
		data.write(stream)
	validate_written(out, mass, clip, compound_belly, static_layer)
	print("written ->", out)


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument("target")
	ap.add_argument("--hull", default="")
	ap.add_argument("--box", action="store_true")
	ap.add_argument("--report", action="store_true", help="support hull from the build report, for hulks smaller than the live model")
	ap.add_argument("--mass", type=float, required=True)
	ap.add_argument("--clip", type=float, default=0, help="floor clamp, game units")
	ap.add_argument("--compound-belly", type=float, default=0,
		help="raised center floor for a two-piece bhkListShape, game units")
	ap.add_argument("--end-bevel", type=float, default=0,
		help="lower nose and tail inset for compound hulls, game units")
	ap.add_argument("--end-floor", type=float, default=0,
		help="hull floor height at the bumper line for compound hulls, game units, 0 keeps it at the clip")
	ap.add_argument("--track-floor", action="store_true",
		help="tracked hull: --clip is the belly height, the floor rises with the belt beyond the ground run")
	ap.add_argument("--output", default="", help="output NIF basename within the vehicle folder")
	ap.add_argument("--static-layer", action="store_true",
		help="author the proxy on collision layer 1 for fixed parked use")
	a = ap.parse_args()
	if not a.box and not a.hull and not a.report:
		sys.exit("need --hull kSymbol, --box or --report")
	if a.compound_belly and not a.box:
		sys.exit("--compound-belly currently requires --box")
	if a.track_floor and a.compound_belly:
		sys.exit("--track-floor shapes one convex hull, not a compound one")
	if a.output and (os.path.basename(a.output) != a.output or not a.output.endswith(".nif")):
		sys.exit("--output must be a .nif basename")
	build(a.target, a.hull, a.box, a.report, a.mass, a.clip,
		a.compound_belly, a.end_bevel, a.end_floor, a.output, a.static_layer, a.track_floor)


if __name__ == "__main__":
	main()
