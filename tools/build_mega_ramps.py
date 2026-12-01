import argparse
import json
import math
import os
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_stunt_ramp import make_material, select_only, count_triangles
from set_root_fade_node import retype_root
import loop_geometry

UNITS = 70.0
SKIRT = -150.0
APPROACH_Y = 600.0
#run-ins start this far underground and meet the deck at zero slope, so no edge stands proud
BURY = -60.0
TAPER = 10.0
FLARE = 12.0
#vanilla FalloutNV texture archives: weathered shack planks for the deck, plywood for the frame
TEXTURES = {
	"boards.dds": "textures\\architecture\\wood shack\\boards.dds",
	"boards_n.dds": "textures\\architecture\\wood shack\\boards_n.dds",
	"stationwoodply.dds": "textures\\architecture\\trainstation\\stationwoodply.dds",
	"stationwoodply_n.dds": "textures\\architecture\\trainstation\\stationwoodply_n.dds",
}

#profile segments in metres and degrees along the driving direction: ease to a height,
#arc between tangent angles at a radius, or a straight line at an angle
#the lip keeps curving so cars leave rotating nose up instead of tipping off the edge
KICKER = [("ease", TAPER, 0.0, "end"), ("arc", 60.0, 0.0, 15.0), ("line", 15.78, 15.0), ("arc", 80.0, 15.0, 26.0)]
RAMPS = {
	"mega_ramp": {"start": BURY, "segments": KICKER, "width": 12.0, "twist": 0.0},
	"mega_ramp_twist": {"start": BURY, "width": 8.0, "twist": 25.0,
		"segments": [("ease", TAPER, 0.0, "end"), ("arc", 30.0, 0.0, 15.0), ("line", 2.67, 15.0), ("arc", 40.0, 15.0, 26.0)]},
	#the bank keeps tightening to the lip, so the last wheels off push the roll on instead of braking it
	"mega_ramp_roll": {"start": BURY, "width": 8.0, "twist": 35.0, "twistEase": "in",
		"segments": [("ease", TAPER, 0.0, "end"), ("arc", 30.0, 0.0, 15.0), ("line", 2.67, 15.0), ("arc", 40.0, 15.0, 26.0)]},
	#centred on its origin: a ref lives in its origin's cell, a long ramp anchored at one end unloads under you
	"mega_tabletop": {"start": BURY, "width": 12.0, "landingWidth": 24.0, "twist": 0.0, "centred": True, "segments": KICKER + [
		("line", 45.0, 0.0), ("arc", 80.0, 0.0, -16.0), ("line", 24.85, -16.0), ("arc", 40.0, -16.0, 0.0),
		("ease", TAPER, BURY / UNITS, "start")]},
	"mega_ramp_landing": {"start": BURY, "width": 24.0, "twist": 0.0, "segments": [
		("line", 16.8, 40.0), ("arc", 10.0, 40.0, 0.0), ("line", 6.0, 0.0), ("arc", 15.0, 0.0, -30.0),
		("line", 12.5, -30.0), ("arc", 30.0, -30.0, 0.0), ("ease", TAPER, BURY / UNITS, "start")]},
	#clothoid ends ramp the load in, the deck turns about one tilted axis so the exit lane steps sideways
	#the edges dish up so a wheel drifting wide is pushed back to the middle by its own spring
	"mega_loop": {"kind": "loop", "radius": 9.0, "transition": 12.0, "width": 6.0, "shift": 7.5,
		"thickness": 0.3, "run": TAPER, "bank": 1.2, "bankRise": 0.25},
	#a wider loop for low fast cars, the same speed presses them into it with 60 percent of the load
	"mega_loop_big": {"kind": "loop", "radius": 15.0, "transition": 20.0, "width": 6.0, "shift": 7.5,
		"thickness": 0.3, "run": TAPER, "bank": 1.2, "bankRise": 0.25},
	#a clothoid into an arc up to vertical, a vertical lip, then a rounded coping onto a deck and a back wall
	"quarter_pipe": {"kind": "pipe", "radius": 3.2, "transition": 2.0, "height": 4.0, "width": 10.0,
		"deck": 2.5, "coping": 0.45, "run": TAPER},
	"quarter_pipe_big": {"kind": "pipe", "radius": 6.0, "transition": 4.0, "height": 8.0, "width": 10.0,
		"deck": 3.0, "coping": 0.45, "run": TAPER},
}
LOOP_STEP = 0.25
BANK_STEPS = 4


def patch_texture_paths(filepath):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses

	with open(filepath, "rb") as stream:
		data = NifFormat.NifFile.from_stream(stream)
	for block in [item for root in data.roots for item in root.tree(unique=True)]:
		if not isinstance(block, NifClasses.BSShaderTextureSet):
			continue
		for index, texture in enumerate(block.textures):
			name = os.path.basename(str(texture).replace("\\", "/")).lower()
			if name:
				if name not in TEXTURES:
					raise RuntimeError(f"unmapped texture {texture}")
				block.textures[index] = TEXTURES[name]
	data.validate()
	with open(filepath, "wb") as stream:
		data.write(stream)


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--textures", required=True)
	parser.add_argument("--meshes", required=True)
	parser.add_argument("--work", required=True)
	parser.add_argument("--only", nargs="*", default=None)
	return parser.parse_args(values)


def profile(spec):
	y, z = APPROACH_Y, spec["start"]
	points = [(y, z)]
	for segment in spec["segments"]:
		kind = segment[0]
		if kind == "line":
			length, angle = segment[1] * UNITS, math.radians(segment[2])
			steps = max(1, math.ceil(segment[1] / 5.0))
			y0, z0 = y, z
			for i in range(1, steps + 1):
				y, z = y0 + length * math.cos(angle) * i / steps, z0 + length * math.sin(angle) * i / steps
				points.append((y, z))
		elif kind == "arc":
			radius, a0, a1 = segment[1] * UNITS, math.radians(segment[2]), math.radians(segment[3])
			k = 1 if a1 > a0 else -1
			y0, z0 = y, z
			steps = max(4, int(abs(segment[3] - segment[2]) / 1.5))
			for i in range(1, steps + 1):
				a = a0 + (a1 - a0) * i / steps
				y = y0 + k * radius * (math.sin(a) - math.sin(a0))
				z = z0 - k * radius * (math.cos(a) - math.cos(a0))
				points.append((y, z))
		else:
			length, target, flat = segment[1] * UNITS, segment[2] * UNITS, segment[3]
			y0, z0 = y, z
			for i in range(1, 9):
				t = i / 8
				shape = 1 - (1 - t) ** 2 if flat == "end" else t * t
				y, z = y0 + length * t, z0 + (target - z0) * shape
				points.append((y, z))
	return points


def twist_lift(spec, y, x, half, start_y, lip_y):
	if not spec["twist"] or lip_y <= start_y:
		return 0.0
	t = min(max((y - start_y) / (lip_y - start_y), 0.0), 1.0)
	t = t * t if spec.get("twistEase") == "in" else t * t * (3 - 2 * t)
	return math.tan(math.radians(spec["twist"])) * (x + half) * t


def deck_grid(spec):
	points = profile(spec)
	half = spec["width"] * UNITS * 0.5
	columns = 6 if spec["twist"] else 1
	start_y = APPROACH_Y + TAPER * UNITS
	lip_y = points[-1][0]
	#a landing flares out past the kicker's lip, long flights drift sideways
	flare_y = points[max(range(len(points)), key=lambda i: (points[i][1], -i))][0]
	landing_half = spec.get("landingWidth", spec["width"]) * UNITS * 0.5
	grid = []
	for y, z in points:
		t = min(max((y - flare_y) / (FLARE * UNITS), 0.0), 1.0)
		row_half = half + (landing_half - half) * t * t * (3 - 2 * t)
		row = []
		for c in range(columns + 1):
			x = -row_half + 2 * row_half * c / columns
			row.append(Vector((x, y, z + twist_lift(spec, y, x, half, start_y, lip_y))))
		grid.append(row)
	if spec.get("centred"):
		shift = -(grid[0][0].y + grid[-1][0].y) * 0.5
		for row in grid:
			for v in row:
				v.y += shift
	return grid


def build_meshes(name, spec):
	grid = deck_grid(spec)
	rows, cols = len(grid), len(grid[0])
	deck_vertices = [v for row in grid for v in row]
	deck_faces = []
	deck_uvs = []
	for r in range(rows - 1):
		for c in range(cols - 1):
			a, b = r * cols + c, r * cols + c + 1
			d, e = (r + 1) * cols + c, (r + 1) * cols + c + 1
			deck_faces.append((a, b, e, d))
	side_vertices, side_faces = [], []

	def wall(column, flip):
		base = len(side_vertices)
		for r in range(rows):
			top = grid[r][column]
			side_vertices.append(top.copy())
			side_vertices.append(Vector((top.x, top.y, SKIRT)))
		for r in range(rows - 1):
			q = (base + 2 * r, base + 2 * r + 1, base + 2 * r + 3, base + 2 * r + 2)
			side_faces.append(q if flip else tuple(reversed(q)))

	def cap(r, flip):
		base = len(side_vertices)
		for c in range(cols):
			top = grid[r][c]
			side_vertices.append(top.copy())
			side_vertices.append(Vector((top.x, top.y, SKIRT)))
		for c in range(cols - 1):
			q = (base + 2 * c, base + 2 * c + 2, base + 2 * c + 3, base + 2 * c + 1)
			side_faces.append(q if flip else tuple(reversed(q)))

	wall(0, False)
	wall(cols - 1, True)
	cap(0, False)
	cap(rows - 1, True)
	return grid, (deck_vertices, deck_faces), (side_vertices, side_faces)


def loop_stations(spec):
	"""(point, across, normal, bank) in game units, across is the car's right and bank scales
	the edge rise, flat on the run-ins and growing with the curvature through the clothoids"""
	radius, transition, run = spec["radius"], spec["transition"], spec["run"]
	loop, tilt = loop_geometry.loop_stations(radius, transition, spec["shift"], LOOP_STEP)
	steps = round(run / LOOP_STEP)
	points = [(0.0, run * i / steps, BURY / UNITS * (1 - i / steps) ** 2) for i in range(steps)]
	frames = [None] * steps
	along = [0.0]
	for a, b in zip(loop, loop[1:]):
		along.append(along[-1] + math.dist(a[0], b[0]))
	for (p, across, normal), s in zip(loop, along):
		t = min(max(min(s, along[-1] - s) / transition, 0.0), 1.0)
		points.append((p[0], p[1] + run, p[2]))
		frames.append((Vector(across), Vector(normal), t * t * (3 - 2 * t)))
	x, y = points[-1][0], points[-1][1]
	points += [(x, y + run * i / steps, BURY / UNITS * (i / steps) ** 2) for i in range(1, steps + 1)]
	frames += [None] * steps
	centre = [Vector(p) * UNITS + Vector((0, APPROACH_Y, 0)) for p in points]
	stations = []
	for i, c in enumerate(centre):
		if frames[i]:
			stations.append((c,) + frames[i])
			continue
		tangent = (centre[min(i + 1, len(centre) - 1)] - centre[max(i - 1, 0)]).normalized()
		across = Vector((1, 0, 0))
		across = (across - tangent * across.dot(tangent)).normalized()
		#deck normal faces the car
		stations.append((c, across, across.cross(tangent), 0.0))
	return stations, tilt


def pipe_stations(spec):
	"""(point, across, normal, bank) in game units along a quarter pipe's profile, the riding
	face turns up from the run-in, the coping and back corner turn the other way"""
	radius, transition, run, coping = spec["radius"], spec["transition"], spec["run"], spec["coping"]
	steps = round(run / LOOP_STEP)
	profile = []
	for i in range(steps):
		t = i / steps
		slope = -2 * BURY / UNITS * (1 - t) / run
		profile.append((run * t, BURY / UNITS * (1 - t) ** 2, math.atan(slope)))
	y, z, heading = run, 0.0, 0.0

	def advance(length, curvature, count):
		nonlocal y, z, heading
		for _ in range(count):
			h = length / count
			mid = heading + curvature(h * 0.5) * h * 0.5
			y += math.cos(mid) * h
			z += math.sin(mid) * h
			heading += curvature(h * 0.5) * h
			profile.append((y, z, heading))

	profile.append((y, z, heading))
	count = max(1, round(transition / 0.1))
	for i in range(count):
		s0 = transition * i / count
		advance(transition / count, lambda h, s0=s0: (s0 + h) / transition / radius, 1)
	arc = (math.pi * 0.5 - heading) * radius
	advance(arc, lambda h: 1 / radius, max(1, round(arc / 0.1)))
	heading = math.pi * 0.5
	lip = spec["height"] - coping - z
	if lip < 0:
		raise RuntimeError("quarter pipe arc tops out above its height")
	advance(lip, lambda h: 0.0, max(1, round(lip / LOOP_STEP)))
	corner = coping * math.pi * 0.5
	advance(corner, lambda h: -1 / coping, 8)
	heading = 0.0
	advance(spec["deck"], lambda h: 0.0, max(1, round(spec["deck"] / LOOP_STEP)))
	advance(corner, lambda h: -1 / coping, 8)
	heading = -math.pi * 0.5
	wall = z - BURY / UNITS
	advance(wall, lambda h: 0.0, max(1, round(wall / LOOP_STEP)))
	across = Vector((1, 0, 0))
	return [(Vector((0.0, py * UNITS + APPROACH_Y, pz * UNITS)), across,
		Vector((0.0, -math.sin(a), math.cos(a))), 0.0) for py, pz, a in profile]


def loop_section(spec):
	"""across offset and edge rise per deck column, left edge first, a quadratic dish each side"""
	half = spec["width"] * UNITS * 0.5
	if not spec.get("bank"):
		return [(-half, 0.0), (half, 0.0)]
	bank, rise = spec["bank"] * UNITS, spec["bankRise"] * UNITS
	outer = [(half - bank + bank * k / BANK_STEPS, rise * (k / BANK_STEPS) ** 2) for k in range(BANK_STEPS + 1)]
	return [(-x, h) for x, h in reversed(outer)] + outer


def loop_meshes(spec):
	stations = pipe_stations(spec) if spec["kind"] == "pipe" else loop_stations(spec)[0]
	centre = [c for c, a, n, b in stations]
	section = loop_section(spec)
	half, thickness = spec["width"] * UNITS * 0.5, spec.get("thickness", 0.0) * UNITS
	along = [0.0]
	for a, b in zip(centre, centre[1:]):
		along.append(along[-1] + (b - a).length)
	count, cols = len(stations), len(section)
	grid = [c + a * x + n * (h * b) for x, h in section for c, a, n, b in stations]
	left_under = [c - a * half - n * thickness for c, a, n, b in stations]
	right_under = [c + a * half - n * thickness for c, a, n, b in stations]
	deck_faces = [(j * count + i, (j + 1) * count + i, (j + 1) * count + i + 1, j * count + i + 1)
		for j in range(cols - 1) for i in range(count - 1)]
	deck = (grid, deck_faces, [(x + half, s) for x, h in section for s in along])
	if spec["kind"] == "pipe":
		#a pipe is solid: side panels under the profile and a floor joining its two buried ends
		end = count - 1
		ro = (cols - 1) * count
		faces = [tuple(range(count)), tuple(ro + i for i in reversed(range(count))), (0, end, ro + end, ro)]
		return centre, deck, (grid, faces, [(p.y, p.z) for p in grid])
	#the frame closes the underside and the walls up to the dished edges
	vertices = grid + left_under + right_under
	lo, ro, lu, ru = 0, (cols - 1) * count, cols * count, (cols + 1) * count
	faces = []
	for i in range(count - 1):
		faces.append((lu + i + 1, ru + i + 1, ru + i, lu + i))
		faces.append((ro + i, ru + i, ru + i + 1, ro + i + 1))
		faces.append((lo + i, lo + i + 1, lu + i + 1, lu + i))
	end = count - 1
	faces.append((lo, lu, ru) + tuple(j * count for j in reversed(range(1, cols))))
	faces.append(tuple(j * count + end for j in range(cols)) + (ru + end, lu + end))
	frame_uv = [(0.0, 0.0)] * len(grid) + [(-thickness, s) for s in along] + [(2 * half + thickness, s) for s in along]
	for i, s in enumerate(along):
		frame_uv[lo + i] = (0.0, s)
		frame_uv[ro + i] = (2 * half, s)
	frame = (vertices, faces, frame_uv)
	return centre, deck, frame


def compact(data):
	vertices, faces, uvs = data
	used = sorted({i for face in faces for i in face})
	index = {old: new for new, old in enumerate(used)}
	return ([vertices[i] for i in used], [tuple(index[i] for i in face) for face in faces], [uvs[i] for i in used])


def loop_object(name, data, material, parent, uv_scale):
	vertices, faces, uvs = data
	mesh = bpy.data.meshes.new(f"{name}Mesh")
	mesh.from_pydata([tuple(v) for v in vertices], [], faces)
	mesh.update()
	obj = bpy.data.objects.new(name, mesh)
	bpy.context.scene.collection.objects.link(obj)
	obj.parent = parent
	if material:
		mesh.materials.append(material)
	layer = mesh.uv_layers.new(name="UVMap")
	for poly in mesh.polygons:
		for loop_index in poly.loop_indices:
			u, v = uvs[mesh.loops[loop_index].vertex_index]
			layer.data[loop_index].uv = (u / uv_scale, v / uv_scale)
	select_only([obj], obj)
	modifier = obj.modifiers.new("Triangulate", "TRIANGULATE")
	bpy.ops.object.modifier_apply(modifier=modifier.name)
	return obj


def loop_collision(name, deck, frame, parent):
	vertices, faces = frame[0], list(frame[1]) + list(deck[1])
	return fixed_collision(loop_object(f"{name}Collision", (vertices, faces, [(0.0, 0.0)] * len(vertices)),
		None, parent, 1.0))


def mesh_object(name, data, material, parent, uv_scale, deck):
	vertices, faces = data
	mesh = bpy.data.meshes.new(f"{name}Mesh")
	mesh.from_pydata([tuple(v) for v in vertices], [], faces)
	mesh.update()
	obj = bpy.data.objects.new(name, mesh)
	bpy.context.scene.collection.objects.link(obj)
	obj.parent = parent
	if material:
		mesh.materials.append(material)
	layer = mesh.uv_layers.new(name="UVMap")
	for poly in mesh.polygons:
		normal = poly.normal
		for loop_index in poly.loop_indices:
			co = mesh.vertices[mesh.loops[loop_index].vertex_index].co
			if deck:
				uv = (co.x / uv_scale, co.y / uv_scale)
			elif abs(normal.x) > abs(normal.y):
				uv = (co.y / uv_scale, co.z / uv_scale)
			else:
				uv = (co.x / uv_scale, co.z / uv_scale)
			layer.data[loop_index].uv = uv
	mid_y = sum(v.co.y for v in mesh.vertices) / max(len(mesh.vertices), 1)
	for poly in mesh.polygons:
		c, n = poly.center, poly.normal
		if deck:
			outward = Vector((0, 0, 1))
		elif abs(n.x) > abs(n.y):
			outward = Vector((1 if c.x > 0 else -1, 0, 0))
		else:
			outward = Vector((0, 1 if c.y > mid_y else -1, 0))
		if n.dot(outward) < 0:
			poly.flip()
	mesh.update()
	select_only([obj], obj)
	modifier = obj.modifiers.new("Triangulate", "TRIANGULATE")
	bpy.ops.object.modifier_apply(modifier=modifier.name)
	return obj


def make_collision(name, grid, deck, sides, parent):
	vertices = [tuple(v) for v in deck[0]]
	faces = list(deck[1])
	offset = len(vertices)
	vertices += [tuple(v) for v in sides[0]]
	faces += [tuple(i + offset for i in face) for face in sides[1]]
	offset = len(vertices)
	cols = len(grid[0])
	for row in grid:
		vertices += [(v.x, v.y, SKIRT) for v in row]
	for r in range(len(grid) - 1):
		for c in range(cols - 1):
			a, d = offset + r * cols + c, offset + (r + 1) * cols + c
			faces.append((a, d, d + 1, a + 1))
	obj = mesh_object(f"{name}Collision", (vertices, faces), None, parent, 300.0, False)
	bpy.ops.object.mode_set(mode="EDIT")
	bpy.ops.mesh.select_all(action="SELECT")
	bpy.ops.mesh.remove_doubles(threshold=0.5)
	bpy.ops.mesh.normals_make_consistent(inside=False)
	bpy.ops.object.mode_set(mode="OBJECT")
	return fixed_collision(obj)


def fixed_collision(obj):
	obj.display_type = "WIRE"
	obj.hide_render = True
	obj.data.materials.append(bpy.data.materials.get("FO_HAV_MAT_WOOD") or bpy.data.materials.new("FO_HAV_MAT_WOOD"))
	bpy.ops.rigidbody.object_add()
	obj.rigid_body.type = "PASSIVE"
	obj.rigid_body.collision_shape = "MESH"
	obj.rigid_body.friction = 0.85
	obj.rigid_body.restitution = 0.03
	obj.nif_collision.body_type = "bhkRigidBody"
	obj.nif_collision.collision_layer = "1"
	obj.nif_collision.motion_system = "MO_SYS_FIXED"
	obj.nif_collision.deactivator_type = "DEACTIVATOR_NEVER"
	obj.nif_collision.solver_deactivation = "SOLVER_DEACTIVATION_OFF"
	obj.nif_collision.quality_type = "MO_QUAL_FIXED"
	obj.nif_collision.mass = 0.0
	obj.nif_collision.penetration_depth = 0.15
	obj.nif_collision.use_blender_properties = False
	return obj


def write_nif(name, args):
	bpy.ops.wm.save_as_mainfile(filepath=os.path.join(args.work, f"{name}.blend"))
	output = os.path.join(args.meshes, f"{name}.nif")
	result = bpy.ops.export_scene.nif(
		filepath=output, animation="GEOM_NIF", force_dds=True, optimise_materials=True,
		stripify=False, epsilon=0.0, scale_correction=1.0, use_visible=True,
		use_renderable=False, plugin_log_level="INFO")
	if "FINISHED" not in result:
		raise RuntimeError(f"NIF export failed: {result}")
	patch_texture_paths(output)
	retype_root(output)


def export_loop(name, spec, args, materials, root):
	centre, deck, frame = loop_meshes(spec)
	deck_obj = loop_object(f"{name}Deck", deck, materials[0], root, 280.0)
	frame_obj = loop_object(f"{name}Frame", compact(frame), materials[1], root, 300.0)
	for obj in (deck_obj, frame_obj):
		obj.nif_object.flags = 0x8000E
	collision = loop_collision(name, deck, frame, root)
	write_nif(name, args)
	points = frame[0]
	report = {
		"bounds": [[min(p[i] for p in points) for i in range(3)], [max(p[i] for p in points) for i in range(3)]],
		"approach_y": APPROACH_Y,
		"radius": spec["radius"],
		"top": max(c.z for c in centre),
	}
	if spec["kind"] == "pipe":
		report["face_y"] = next(a.y for a, b in zip(centre, centre[1:]) if b.z - a.z > abs(b.y - a.y) * 50)
	else:
		report["exit_x"] = centre[-1].x
	report["visual_triangles"] = count_triangles(deck_obj) + count_triangles(frame_obj)
	report["collision_triangles"] = count_triangles(collision)
	return report


def export(name, spec, args, materials):
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	root = bpy.data.objects.new(name, None)
	bpy.context.scene.collection.objects.link(root)
	if spec.get("kind") in ("loop", "pipe"):
		return export_loop(name, spec, args, materials, root)
	grid, deck, sides = build_meshes(name, spec)
	deck_obj = mesh_object(f"{name}Deck", deck, materials[0], root, 280.0, True)
	side_obj = mesh_object(f"{name}Frame", sides, materials[1], root, 300.0, False)
	for obj in (deck_obj, side_obj):
		obj.nif_object.flags = 0x8000E
	collision = make_collision(name, grid, deck, sides, root)
	write_nif(name, args)
	points = [v for row in grid for v in row] + [Vector((v.x, v.y, SKIRT)) for v in grid[0]]
	lo = [min(p[i] for p in points) for i in range(3)]
	hi = [max(p[i] for p in points) for i in range(3)]
	lip = grid[-1]
	return {
		"bounds": [lo, hi],
		"approach_y": APPROACH_Y,
		"lip_y": lip[0].y,
		"lip_height_low": min(v.z for v in lip),
		"lip_height_high": max(v.z for v in lip),
		"lip_angle": math.degrees(math.atan2(lip[0].z - grid[-2][0].z, lip[0].y - grid[-2][0].y)),
		"twist": spec["twist"],
		"visual_triangles": count_triangles(deck_obj) + count_triangles(side_obj),
		"collision_triangles": count_triangles(collision),
	}


def main():
	args = parse_args()
	os.makedirs(args.work, exist_ok=True)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0
	texture = lambda name: os.path.join(args.textures, name)
	materials = (
		make_material("mega_ramp_deck", texture("boards.dds"), texture("boards_n.dds")),
		make_material("mega_ramp_frame", texture("stationwoodply.dds"), texture("stationwoodply_n.dds")),
	)
	path = os.path.join(args.work, "build_report.json")
	report = {}
	if args.only and os.path.exists(path):
		with open(path, encoding="utf-8") as stream:
			report = json.load(stream)
	report.update({name: export(name, spec, args, materials) for name, spec in RAMPS.items()
		if not args.only or name in args.only})
	report = {name: report[name] for name in RAMPS if name in report}
	with open(path, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
