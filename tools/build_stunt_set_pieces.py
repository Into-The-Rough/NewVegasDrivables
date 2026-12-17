import argparse
import json
import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_stunt_ramp import make_material, select_only, count_triangles
import build_mega_ramps
from build_mega_ramps import loop_object, fixed_collision, write_nif

#the Thunderdome's air and fire set pieces. every model stands on its origin at ground level except the
#hoop, which floats on its centre. sizes in game units
PIECES = {
	#a plane flies through along y, 30 m clear for the twin's 15.7 m span
	"stunt_hoop": {"kind": "hoop", "radius": 1050.0, "tube": 40.0, "stripes": 24, "bays": 36},
	#a car leaving the kicker at 20 to 30 m/s passes 16.4 m up, 15 m past the lip
	"stunt_ring_of_fire": {"kind": "ring", "radius": 330.0, "tube": 30.0, "stripes": 8, "height": 1148.0, "post": 36.0},
	#a quonset shed open at both ends, a plane flies through along y
	"stunt_hangar": {"kind": "hangar", "radius": 1100.0, "skin": 25.0, "length": 3500.0, "ribs": 8, "rib": 50.0},
	#a frame cars drive through along y with fire laid across its opening
	"stunt_fire_gate": {"kind": "gate", "span": 940.0, "height": 600.0, "post": 40.0, "board": 140.0},
	#a balloon basket comes alongside to take the prize crate hanging off the arm, the post stays clear of it
	"stunt_key_pole": {"kind": "pole", "height": 1400.0, "post": 22.0, "arm": 170.0, "crate": (52.0, 36.0, 36.0), "drop": 70.0},
	#one of the knife edge's pair: a square tower a plane banks between, its faces upright so the gap is the same at any height
	"stunt_knife_tower": {"kind": "tower", "height": 2450.0, "width": 360.0, "band": 245.0, "plinth": 60.0, "cap": 50.0},
	#a fabric cross a balloon lands on, flat on the floor
	"stunt_target": {"kind": "target", "arm": 700.0, "width": 80.0, "centre": 130.0},
	#a pylon of the air race, a plane rounds it on the outside: a round shaft tapering to its head
	"stunt_pylon": {"kind": "pylon", "height": 2480.0, "foot": 210.0, "head": 90.0, "band": 248.0, "plinth": 50.0, "sides": 12},
	#a timber mast with a cross arm for two lamps, the generator stands the lamps and the light on it
	"stunt_light_mast": {"kind": "mast", "height": 900.0, "post": 15.0, "arm": 110.0},
	#a pole flying a striped sock along its own +x
	"stunt_windsock": {"kind": "windsock", "height": 620.0, "post": 7.0, "length": 230.0, "mouth": 36.0, "tail": 14.0, "band": 46.0},
	#paint on the floor: a length of lane edge along y, and a chequered start line across x
	"stunt_lane_line": {"kind": "line", "length": 900.0, "width": 26.0},
	"stunt_start_line": {"kind": "start", "width": 1200.0, "square": 60.0, "rows": 2},
	#the board at the arrival that says what lies which way
	"stunt_board": {"kind": "board", "width": 760.0, "tall": 380.0, "foot": 190.0, "post": 16.0},
	#the rumble lane, driven along y: bars lying across it one every pitch, each a smooth rise and fall a wheel rides
	#over and too low for a bumper probe to read. staggered bars lie on the left half and the right in turn
	"stunt_rumble_ripples": {"kind": "rumble", "width": 800.0, "bar": 120.0, "pitch": 120.0, "height": 4.0, "count": 12},
	"stunt_rumble_humps": {"kind": "rumble", "width": 800.0, "bar": 180.0, "pitch": 360.0, "height": 8.0, "count": 5},
	"stunt_rumble_stagger": {"kind": "rumble", "width": 800.0, "bar": 180.0, "pitch": 180.0, "height": 8.0, "count": 10, "stagger": True},
	"stunt_rumble_rollers": {"kind": "rumble", "width": 800.0, "bar": 1400.0, "pitch": 1400.0, "height": 20.0, "count": 3},
}
#one name board for each piece of the arena, each a cell of the sign sheet: two columns of eight, the last cell blank
SIGNS = ("TABLETOP", "GAP JUMP", "RING OF FIRE", "TWIST", "BARREL ROLL", "BIG LOOP", "LOOP", "QUARTER PIPES", "TRUCK JUMP",
	"FIRE GATES", "HANGAR", "KNIFE EDGE", "CRUSH YARD", "SKATEPARK", "AIRSTRIP")
SIGN_COLUMNS, SIGN_ROWS = 2, 8
for index, text in enumerate(SIGNS):
	PIECES[f"stunt_sign_{index + 1:02d}"] = {"kind": "sign", "cell": index, "text": text, "width": 480.0, "tall": 120.0, "foot": 210.0, "post": 12.0}
TEXTURES = {
	"stunt_stripes.dds": "textures\\drivables\\stunts\\stunt_stripes.dds",
	"stunt_stripes_n.dds": "textures\\drivables\\stunts\\stunt_stripes_n.dds",
	"nvnellisafbhangarroof_d.dds": "textures\\architecture\\nellis afb\\nvnellisafbhangarroof_d.dds",
	"nvnellisafbhangarroof_n.dds": "textures\\architecture\\nellis afb\\nvnellisafbhangarroof_n.dds",
	"radiotower01_twr.dds": "textures\\architecture\\wasteland\\radiotower01_twr.dds",
	"radiotower01_twr_n.dds": "textures\\architecture\\wasteland\\radiotower01_twr_n.dds",
	"stunt_signs.dds": "textures\\drivables\\stunts\\stunt_signs.dds",
	"stunt_signs_n.dds": "textures\\drivables\\stunts\\stunt_signs_n.dds",
	"stunt_board.dds": "textures\\drivables\\stunts\\stunt_board.dds",
	"stunt_board_n.dds": "textures\\drivables\\stunts\\stunt_board_n.dds",
}
#where the stripe texture is all one colour across its width, a share of it: the red band and the cream
RED_BAND, CREAM_BAND = (0.08, 0.40), (0.60, 0.92)
#a rumble bar starts this far under the floor, slopes down to it over this much at the lane's edge and this much at the
#lane's middle, and is this many rows long
RUMBLE_SINK, RUMBLE_EDGE, RUMBLE_SPLIT, RUMBLE_ROWS = 1.0, 80.0, 30.0, 24


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--textures", required=True)
	parser.add_argument("--meshes", required=True)
	parser.add_argument("--work", required=True)
	parser.add_argument("--only", nargs="*", default=None)
	return parser.parse_args(values)


def torus(major, minor, segments, sides, centre=(0.0, 0.0, 0.0), stripes=1):
	"""a ring in the x-z plane round centre, the tube's u runs round the ring in stripe pairs"""
	vertices, uvs, faces = [], [], []
	cx, cy, cz = centre
	for i in range(segments + 1):
		a = 2 * math.pi * i / segments
		for j in range(sides + 1):
			b = 2 * math.pi * j / sides
			r = major + minor * math.cos(b)
			vertices.append((cx + r * math.cos(a), cy + minor * math.sin(b), cz + r * math.sin(a)))
			uvs.append((stripes * i / segments, j / sides))
	for i in range(segments):
		for j in range(sides):
			k = i * (sides + 1) + j
			faces.append((k, k + 1, k + sides + 2, k + sides + 1))
	return vertices, faces, uvs


def tube(a, b, radius, sides=6, scale=300.0):
	"""a closed prism of radius between two points"""
	import mathutils
	a, b = mathutils.Vector(a), mathutils.Vector(b)
	axis = (b - a).normalized()
	side = axis.orthogonal().normalized()
	other = axis.cross(side)
	vertices, faces, uvs = [], [], []
	length = (b - a).length
	for end, centre in enumerate((a, b)):
		for k in range(sides + 1):
			t = 2 * math.pi * k / sides
			vertices.append(tuple(centre + (side * math.cos(t) + other * math.sin(t)) * radius))
			uvs.append((0.02 + 0.12 * k / sides, end * length / (scale * 4)))
	row = sides + 1
	for k in range(sides):
		faces.append((k, k + 1, row + k + 1, row + k))
	faces.append(tuple(range(sides - 1, -1, -1)))
	faces.append(tuple(row + k for k in range(sides)))
	return vertices, faces, uvs


def truss_ring(major, rail, gap, bays, centre=(0.0, 0.0, 0.0), stripes=1):
	"""two rails side by side round a ring tied by struts and diagonals, rails in stripes, lattice in steel"""
	cx, cy, cz = centre
	rails = [torus(major, rail, bays * 4, 10, (cx, cy + s * gap, cz), stripes) for s in (-1, 1)]
	lattice = []
	def at(k, s, lift=0.0):
		a = 2 * math.pi * k / bays
		r = major + lift
		return (cx + r * math.cos(a), cy + s * gap, cz + r * math.sin(a))
	for k in range(bays):
		lattice.append(tube(at(k, -1), at(k, 1), rail * 0.45))
		lattice.append(tube(at(k, -1), at(k + 0.5, 1), rail * 0.3, 4))
		lattice.append(tube(at(k + 0.5, 1), at(k + 1, -1), rail * 0.3, 4))
	return join(*rails), join(*lattice)


def box(lo, hi, scale=300.0):
	"""an axis aligned box, uvs projected along each face's own plane, every face wound to look out of it"""
	(x0, y0, z0), (x1, y1, z1) = lo, hi
	corners = [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0), (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]
	quads = [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
	vertices, faces, uvs = [], [], []
	for quad in quads:
		points = [corners[i] for i in quad]
		span = [max(p[k] for p in points) - min(p[k] for p in points) for k in range(3)]
		flat = span.index(min(span))
		axes = [k for k in range(3) if k != flat]
		base = len(vertices)
		for p in points:
			vertices.append(p)
			uvs.append((p[axes[0]] / scale, p[axes[1]] / scale))
		faces.append(tuple(range(base, base + 4)))
	return vertices, faces, uvs


def banded(half, z0, z1, band):
	"""the four upright faces of a square shaft, the stripe texture's pair of bands climbing it one colour every band"""
	corners = [(-half, -half), (half, -half), (half, half), (-half, half)]
	vertices, faces, uvs = [], [], []
	for k in range(4):
		(ax, ay), (bx, by) = corners[k], corners[(k + 1) % 4]
		base = len(vertices)
		for x, y, z, across in ((ax, ay, z0, 0.0), (bx, by, z0, 1.0), (bx, by, z1, 1.0), (ax, ay, z1, 0.0)):
			vertices.append((x, y, z))
			uvs.append((z / (band * 2), across))
		faces.append(tuple(range(base, base + 4)))
	return vertices, faces, uvs


def frustum(a, b, r0, r1, sides, band):
	"""a closed round shaft from a to b narrowing from r0 to r1, the stripe pair running its length one colour every band.
	every face is wound to look out of it"""
	import mathutils
	a, b = mathutils.Vector(a), mathutils.Vector(b)
	axis = (b - a).normalized()
	side = axis.orthogonal().normalized()
	other = axis.cross(side)
	length = (b - a).length
	vertices, faces, uvs = [], [], []
	ring = lambda centre, radius, k: tuple(centre + (side * math.cos(2 * math.pi * k / sides) + other * math.sin(2 * math.pi * k / sides)) * radius)
	for k in range(sides):
		base = len(vertices)
		for centre, radius, along, turn in ((a, r0, 0.0, k), (a, r0, 0.0, k + 1), (b, r1, length, k + 1), (b, r1, length, k)):
			vertices.append(ring(centre, radius, turn))
			uvs.append((along / (band * 2), turn / sides))
		faces.append(tuple(range(base, base + 4)))
	for centre, radius, along, order in ((a, r0, 0.0, range(sides - 1, -1, -1)), (b, r1, length, range(sides))):
		base = len(vertices)
		for k in order:
			vertices.append(ring(centre, radius, k))
			uvs.append((along / (band * 2), k / sides))
		faces.append(tuple(range(base, base + sides)))
	return vertices, faces, uvs


def painted(lo, hi, band):
	"""a closed slab every face of which reads one colour of the stripe texture, its v running along y"""
	vertices, faces, _ = box(lo, hi)
	u0, u1 = band
	x0, x1 = lo[0], hi[0]
	uvs = [(u0 + (u1 - u0) * (x - x0) / (x1 - x0), y / 256.0) for x, y, _ in vertices]
	return vertices, faces, uvs


def rumble_bar(y0, length, height, x0, x1, edge0, edge1, band):
	"""one bar across the lane from x0 to x1, starting at y0: its top rises and falls once along y as a raised cosine and
	slopes down over edge0 and edge1 at its two sides. returns the drawn top, wound to face up, and a closed solid under it"""
	columns = (x0, x0 + edge0, x1 - edge1, x1)
	u = (band[0] + band[1]) * 0.5
	vertices, uvs, top = [], [], []
	for i in range(RUMBLE_ROWS + 1):
		y = y0 + length * i / RUMBLE_ROWS
		rise = (height + RUMBLE_SINK) * (1 - math.cos(2 * math.pi * i / RUMBLE_ROWS)) * 0.5
		for j, x in enumerate(columns):
			vertices.append((x, y, (rise if j in (1, 2) else 0.0) - RUMBLE_SINK))
			uvs.append((u, y / 256.0))
	at = lambda i, j: i * 4 + j
	for i in range(RUMBLE_ROWS):
		for j in range(3):
			top.append((at(i, j), at(i, j + 1), at(i + 1, j + 1), at(i + 1, j)))
	#the underside shares the top's rim and hangs below it inside
	solid, under = list(vertices), {}
	for i in range(1, RUMBLE_ROWS):
		for j in (1, 2):
			under[i, j] = len(solid)
			solid.append((columns[j], y0 + length * i / RUMBLE_ROWS, -RUMBLE_SINK - 8.0))
	below = lambda i, j: under.get((i, j), at(i, j))
	bottom = [(below(i, j), below(i + 1, j), below(i + 1, j + 1), below(i, j + 1)) for i in range(RUMBLE_ROWS) for j in range(3)]
	return (vertices, top, uvs), (solid, top + bottom, [(0.0, 0.0)] * len(solid))


def panel(lo, hi, front, blank):
	"""a closed board whose face toward -y shows one rectangle of its sheet upright, the rest of it a blank patch.
	rectangles are left, bottom, right, top with v rising up the sheet"""
	(x0, y0, z0), (x1, y1, z1) = lo, hi
	vertices, faces, _ = box(lo, hi)
	uvs = []
	for x, y, z in vertices:
		uvs.append((blank[0] + (blank[2] - blank[0]) * (x - x0) / (x1 - x0), blank[1] + (blank[3] - blank[1]) * (z - z0) / (z1 - z0)))
	#box lists its faces bottom, top, then the -y face third
	for index in range(8, 12):
		x, _, z = vertices[index]
		uvs[index] = (front[0] + (front[2] - front[0]) * (x - x0) / (x1 - x0), front[1] + (front[3] - front[1]) * (z - z0) / (z1 - z0))
	return vertices, faces, uvs


def join(*parts):
	vertices, faces, uvs = [], [], []
	for v, f, u in parts:
		base = len(vertices)
		vertices += list(v)
		uvs += list(u)
		faces += [tuple(i + base for i in face) for face in f]
	return vertices, faces, uvs


def outward(obj):
	select_only([obj], obj)
	bpy.ops.object.mode_set(mode="EDIT")
	bpy.ops.mesh.select_all(action="SELECT")
	bpy.ops.mesh.normals_make_consistent(inside=False)
	bpy.ops.object.mode_set(mode="OBJECT")
	return obj


def shell(radius, skin, length, segments, ribs, rib):
	"""a closed half-tube skin, plus arch ribs inside and heavier frames at both open ends"""
	parts = []
	inner, outer = radius, radius + skin
	half = length * 0.5
	vertices, faces, uvs = [], [], []
	rows = segments + 1
	for side, r in ((0, outer), (1, inner)):
		for e, y in enumerate((-half, half)):
			for i in range(rows):
				a = math.pi * i / segments
				vertices.append((r * math.cos(a), y, r * math.sin(a)))
				uvs.append((y / 1024.0, a * r / 1024.0))
	def at(side, end, i):
		return (side * 2 + end) * rows + i
	for i in range(segments):
		faces.append((at(0, 0, i), at(0, 0, i + 1), at(0, 1, i + 1), at(0, 1, i)))
		faces.append((at(1, 0, i), at(1, 1, i), at(1, 1, i + 1), at(1, 0, i + 1)))
		for end in (0, 1):
			faces.append((at(0, end, i), at(1, end, i), at(1, end, i + 1), at(0, end, i + 1)))
	for i in (0, segments):
		faces.append((at(0, 0, i), at(1, 0, i), at(1, 1, i), at(0, 1, i)))
	parts.append((vertices, faces, uvs))
	frames = []
	for k in range(ribs + 1):
		y = -half + length * k / ribs
		depth, width = (rib * 2.2, rib * 2.0) if k in (0, ribs) else (rib, rib)
		y0, y1 = (y, y + width) if k == 0 else (y - width, y) if k == ribs else (y - width * 0.5, y + width * 0.5)
		frames.append(arch(inner - depth, outer + (depth * 0.5 if k in (0, ribs) else 0), y0, y1, segments))
	return join(*parts), join(*frames)


def arch(r0, r1, y0, y1, segments):
	"""a closed half ring of rectangular section between two radii"""
	vertices, faces, uvs = [], [], []
	rows = segments + 1
	for r in (r1, r0):
		for y in (y0, y1):
			for i in range(rows):
				a = math.pi * i / segments
				vertices.append((r * math.cos(a), y, r * math.sin(a)))
				uvs.append((y / 300.0, a * r / 300.0))
	def at(ring, end, i):
		return (ring * 2 + end) * rows + i
	for i in range(segments):
		faces.append((at(0, 0, i), at(0, 0, i + 1), at(0, 1, i + 1), at(0, 1, i)))
		faces.append((at(1, 0, i), at(1, 1, i), at(1, 1, i + 1), at(1, 0, i + 1)))
		for end in (0, 1):
			faces.append((at(0, end, i), at(1, end, i), at(1, end, i + 1), at(0, end, i + 1)))
	for i in (0, segments):
		faces.append((at(0, 0, i), at(1, 0, i), at(1, 1, i), at(0, 1, i)))
	return vertices, faces, uvs


def mesh(name, data, material, root, smooth=True, wound=False):
	#faces that share no corners are each their own island, and blender's guess at which way an island faces is wrong
	#for a post beside a board. data already wound to face out keeps its winding
	obj = loop_object(name, data, material, root, 1.0)
	if not wound:
		outward(obj)
	if smooth:
		for poly in obj.data.polygons:
			poly.use_smooth = True
	obj.nif_object.flags = 0x8000E
	return obj


def collision(name, data, root):
	vertices, faces, _ = data
	obj = loop_object(f"{name}Collision", (vertices, faces, [(0.0, 0.0)] * len(vertices)), None, root, 1.0)
	return fixed_collision(outward(obj))


def bounds(objects):
	points = [obj.matrix_world @ v.co for obj in objects for v in obj.data.vertices]
	return [[min(p[i] for p in points) for i in range(3)], [max(p[i] for p in points) for i in range(3)]]


def build(name, spec, materials, root):
	stripes, wood, metal, steel, signs, board = materials
	if spec["kind"] == "hoop":
		major = spec["radius"] + spec["tube"] * 2.2
		rails, lattice = truss_ring(major, spec["tube"] * 0.75, spec["tube"] * 1.6, spec["bays"], stripes=spec["stripes"])
		visual = [mesh(f"{name}Rails", rails, stripes, root), mesh(f"{name}Lattice", lattice, steel, root, smooth=False)]
		solid = collision(name, join(*[torus(major, spec["tube"] * 0.75, 48, 6, (0.0, s * spec["tube"] * 1.6, 0.0)) for s in (-1, 1)]), root)
	elif spec["kind"] == "ring":
		height, radius, pipe, post = spec["height"], spec["radius"], spec["tube"], spec["post"]
		centre = (0.0, 0.0, height)
		rails, lattice = truss_ring(radius + pipe * 2, pipe * 0.7, pipe * 1.4, 24, centre, spec["stripes"])
		ring = join(rails, lattice)
		x = radius + 3.2 * pipe + post * 0.5
		legs = join(*[box((s * x - post * 0.5, -post * 0.5, 0.0), (s * x + post * 0.5, post * 0.5, height + post)) for s in (-1, 1)],
			*[box((s * x - post * 2, -post * 2, 0.0), (s * x + post * 2, post * 2, post * 0.6)) for s in (-1, 1)],
			*[box((s * x - post * 0.4, -post * 1.6, 0.0), (s * x + post * 0.4, post * 1.6, height * 0.35)) for s in (-1, 1)])
		visual = [mesh(f"{name}Rails", rails, stripes, root), mesh(f"{name}Lattice", lattice, steel, root, smooth=False),
			mesh(f"{name}Legs", legs, wood, root, smooth=False)]
		solid = collision(name, join(torus(radius + pipe * 2, pipe * 2, 36, 6, centre), legs), root)
	elif spec["kind"] == "hangar":
		skin, frames = shell(spec["radius"], spec["skin"], spec["length"], 48, spec["ribs"], spec["rib"])
		visual = [mesh(f"{name}Skin", skin, metal, root), mesh(f"{name}Frames", frames, wood, root)]
		coarse, _ = shell(spec["radius"], spec["skin"], spec["length"], 20, spec["ribs"], spec["rib"])
		solid = collision(name, coarse, root)
	elif spec["kind"] == "pole":
		height, post, arm, drop = spec["height"], spec["post"], spec["arm"], spec["drop"]
		cx, cy, cz = spec["crate"]
		top = height + post
		frame = join(tube((0.0, 0.0, 0.0), (0.0, 0.0, top), post, 8),
			box((-post * 4, -post * 4, 0.0), (post * 4, post * 4, post * 1.2)),
			box((-post, -post * 0.5, height - post * 0.5), (arm + post, post * 0.5, height + post * 0.5)),
			tube((post * 0.8, 0.0, height - post * 5), (arm * 0.6, 0.0, height - post * 0.4), post * 0.3, 4))
		crate = box((arm - cx / 2, -cy / 2, height - drop - cz), (arm + cx / 2, cy / 2, height - drop), 120.0)
		line = tube((arm, 0.0, height - drop), (arm, 0.0, height - post * 0.5), 1.5, 4)
		visual = [mesh(f"{name}Post", frame, wood, root, smooth=False), mesh(f"{name}Crate", crate, stripes, root, smooth=False),
			mesh(f"{name}Line", line, steel, root, smooth=False)]
		solid = collision(name, frame, root)
	elif spec["kind"] == "tower":
		height, half, plinth, cap = spec["height"], spec["width"] * 0.5, spec["plinth"], spec["cap"]
		shaft = banded(half, plinth, height - cap, spec["band"])
		#a timber foot and head, each standing out past the shaft on the three sides away from nothing a wing reaches
		timber = join(box((-half - 40.0, -half - 40.0, 0.0), (half + 40.0, half + 40.0, plinth)),
			box((-half - 20.0, -half - 20.0, height - cap), (half + 20.0, half + 20.0, height)))
		visual = [mesh(f"{name}Shaft", shaft, stripes, root, smooth=False, wound=True), mesh(f"{name}Timber", timber, wood, root, smooth=False, wound=True)]
		solid = collision(name, join(box((-half, -half, plinth), (half, half, height - cap)), timber), root)
	elif spec["kind"] == "pylon":
		height, plinth = spec["height"], spec["plinth"]
		shaft = frustum((0.0, 0.0, plinth), (0.0, 0.0, height), spec["foot"], spec["head"], spec["sides"], spec["band"])
		foot = spec["foot"] + 40.0
		timber = box((-foot, -foot, 0.0), (foot, foot, plinth))
		visual = [mesh(f"{name}Shaft", shaft, stripes, root, wound=True), mesh(f"{name}Timber", timber, wood, root, smooth=False, wound=True)]
		solid = collision(name, join(frustum((0.0, 0.0, plinth), (0.0, 0.0, height), spec["foot"], spec["head"], 8, spec["band"]), timber), root)
	elif spec["kind"] == "mast":
		height, post, arm = spec["height"], spec["post"], spec["arm"]
		frame = join(tube((0.0, 0.0, 0.0), (0.0, 0.0, height), post, 8),
			box((-post * 3, -post * 3, 0.0), (post * 3, post * 3, post * 1.4)),
			box((-arm - post, -post * 0.7, height - post * 1.4), (arm + post, post * 0.7, height)),
			tube((0.0, 0.0, height - arm), (arm * 0.8, 0.0, height - post), post * 0.35, 4),
			tube((0.0, 0.0, height - arm), (-arm * 0.8, 0.0, height - post), post * 0.35, 4))
		visual = [mesh(f"{name}Frame", frame, wood, root, smooth=False)]
		solid = collision(name, join(box((-post, -post, 0.0), (post, post, height)), box((-post * 3, -post * 3, 0.0), (post * 3, post * 3, post * 1.4))), root)
	elif spec["kind"] == "windsock":
		height, post, length = spec["height"], spec["post"], spec["length"]
		pole = join(tube((0.0, 0.0, 0.0), (0.0, 0.0, height + spec["mouth"]), post, 6),
			box((-post * 3, -post * 3, 0.0), (post * 3, post * 3, post * 1.5)))
		sock = frustum((post, 0.0, height), (post + length, 0.0, height - length * 0.12), spec["mouth"], spec["tail"], 10, spec["band"])
		visual = [mesh(f"{name}Pole", pole, wood, root, smooth=False), mesh(f"{name}Sock", sock, stripes, root, wound=True)]
		solid = collision(name, pole, root)
	elif spec["kind"] == "line":
		half, wide = spec["length"] * 0.5, spec["width"] * 0.5
		visual = [mesh(f"{name}Paint", painted((-wide, -half, 0.6), (wide, half, 2.2), CREAM_BAND), stripes, root, smooth=False, wound=True)]
		#paint has nothing to hit, the body is a pad under the floor
		solid = collision(name, box((-wide, -wide, -40.0), (wide, wide, -20.0)), root)
	elif spec["kind"] == "start":
		square, rows = spec["square"], spec["rows"]
		count = int(spec["width"] / square)
		squares = [painted((-spec["width"] * 0.5 + i * square, (j - rows * 0.5) * square, 0.6),
			(-spec["width"] * 0.5 + (i + 1) * square, (j + 1 - rows * 0.5) * square, 2.2), CREAM_BAND if (i + j) % 2 else RED_BAND)
			for i in range(count) for j in range(rows)]
		visual = [mesh(f"{name}Paint", join(*squares), stripes, root, smooth=False, wound=True)]
		solid = collision(name, box((-square, -square, -40.0), (square, square, -20.0)), root)
	elif spec["kind"] in ("sign", "board"):
		half, tall, foot, post = spec["width"] * 0.5, spec["tall"], spec["foot"], spec["post"]
		if spec["kind"] == "sign":
			column, row = spec["cell"] // SIGN_ROWS, spec["cell"] % SIGN_ROWS
			front = (column / SIGN_COLUMNS, 1 - (row + 1) / SIGN_ROWS, (column + 1) / SIGN_COLUMNS, 1 - row / SIGN_ROWS)
			#the sheet's last cell is bare board
			blank = (1 - 0.8 / SIGN_COLUMNS, 0.2 / SIGN_ROWS, 1 - 0.2 / SIGN_COLUMNS, 0.8 / SIGN_ROWS)
			sheet = signs
		else:
			front, blank, sheet = (0.0, 0.0, 1.0, 1.0), (0.01, 0.01, 0.05, 0.05), board
		face = panel((-half, -4.0, foot), (half, 4.0, foot + tall), front, blank)
		reach = half * 0.8
		posts = join(*[box((s * reach - post * 0.5, 4.0, 0.0), (s * reach + post * 0.5, 4.0 + post, foot + tall + post)) for s in (-1, 1)],
			*[box((s * reach - post, 4.0 - post, 0.0), (s * reach + post, 4.0 + post * 2, post)) for s in (-1, 1)])
		visual = [mesh(f"{name}Face", face, sheet, root, smooth=False, wound=True), mesh(f"{name}Posts", posts, wood, root, smooth=False, wound=True)]
		solid = collision(name, join(box((-half, -4.0, foot), (half, 4.0, foot + tall)), posts), root)
	elif spec["kind"] == "rumble":
		half = spec["width"] * 0.5
		tops, solids = [], []
		for k in range(spec["count"]):
			if spec.get("stagger"):
				side = (-half, 0.0, RUMBLE_EDGE, RUMBLE_SPLIT) if k % 2 else (0.0, half, RUMBLE_SPLIT, RUMBLE_EDGE)
			else:
				side = (-half, half, RUMBLE_EDGE, RUMBLE_EDGE)
			top, solid = rumble_bar(k * spec["pitch"], spec["bar"], spec["height"], *side, CREAM_BAND if k % 2 else RED_BAND)
			tops.append(top)
			solids.append(solid)
		visual = [mesh(f"{name}Bars", join(*tops), stripes, root, wound=True)]
		solid = collision(name, join(*solids), root)
	elif spec["kind"] == "target":
		arm, width, centre = spec["arm"], spec["width"], spec["centre"]
		cloth = join(box((-arm, -width, 0.0), (arm, width, 2.0), 160.0), box((-width, -arm, 0.0), (width, arm, 2.0), 160.0))
		visual = [mesh(f"{name}Cloth", cloth, stripes, root, smooth=False),
			mesh(f"{name}Centre", box((-centre, -centre, 0.0), (centre, centre, 3.0), 260.0), wood, root, smooth=False)]
		#a buried pad, the cloth lies under every wheel and foot
		solid = collision(name, box((-width, -width, -40.0), (width, width, -20.0)), root)
	else:
		span, height, post, board = spec["span"], spec["height"], spec["post"], spec["board"]
		x = span * 0.5 + post * 0.5
		frame = join(*[box((s * x - post * 0.5, -post * 0.5, 0.0), (s * x + post * 0.5, post * 0.5, height + board)) for s in (-1, 1)],
			box((-x - post, -post * 0.6, height), (x + post, post * 0.6, height + post * 1.5)),
			*[box((s * x - post * 0.5, -post * 1.8, 0.0), (s * x + post * 0.5, post * 1.8, post)) for s in (-1, 1)])
		sign = box((-span * 0.36, -post * 0.3, height + post * 1.5), (span * 0.36, post * 0.3, height + post * 1.5 + board), 280.0)
		visual = [mesh(f"{name}Frame", frame, wood, root, smooth=False), mesh(f"{name}Board", sign, stripes, root, smooth=False)]
		solid = collision(name, frame, root)
	return visual, solid


def main():
	args = parse_args()
	os.makedirs(args.work, exist_ok=True)
	build_mega_ramps.TEXTURES.update(TEXTURES)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0
	texture = lambda name: os.path.join(args.textures, name)
	report_path = os.path.join(args.work, "build_report.json")
	report = {}
	if args.only and os.path.exists(report_path):
		with open(report_path, encoding="utf-8") as stream:
			report = json.load(stream)
	for name, spec in PIECES.items():
		if args.only and name not in args.only:
			continue
		bpy.ops.object.select_all(action="SELECT")
		bpy.ops.object.delete(use_global=False)
		for block in list(bpy.data.meshes) + list(bpy.data.materials) + list(bpy.data.images):
			if block.users == 0:
				if isinstance(block, bpy.types.Mesh): bpy.data.meshes.remove(block)
				elif isinstance(block, bpy.types.Material): bpy.data.materials.remove(block)
				else: bpy.data.images.remove(block)
		materials = (
			make_material("stunt_stripes", texture("stunt_stripes.dds"), texture("stunt_stripes_n.dds")),
			make_material("stunt_wood", texture("stationwoodply.dds"), texture("stationwoodply_n.dds")),
			make_material("stunt_hangar", texture("nvnellisafbhangarroof_d.dds"), texture("nvnellisafbhangarroof_n.dds")),
			make_material("stunt_steel", texture("radiotower01_twr.dds"), texture("radiotower01_twr_n.dds")),
			make_material("stunt_signs", texture("stunt_signs.dds"), texture("stunt_signs_n.dds")),
			make_material("stunt_board", texture("stunt_board.dds"), texture("stunt_board_n.dds")),
		)
		root = bpy.data.objects.new(name, None)
		bpy.context.scene.collection.objects.link(root)
		visual, solid = build(name, spec, materials, root)
		write_nif(name, args)
		report[name] = {
			"bounds": bounds(visual),
			"visual_triangles": sum(count_triangles(obj) for obj in visual),
			"collision_triangles": count_triangles(solid),
			**{k: list(v) if isinstance(v, tuple) else v for k, v in spec.items() if k != "kind"},
		}
	with open(report_path, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
