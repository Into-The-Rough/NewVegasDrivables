import argparse
import io
import json
import math
import os
import sys
import zipfile

import bmesh
import bpy
from mathutils import Vector
from mathutils.geometry import tessellate_polygon

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_stunt_ramp import make_material, select_only, count_triangles
import build_mega_ramps
from build_mega_ramps import loop_object, fixed_collision, write_nif

#the Thunderdome skatepark, the pieces of one kit model cut apart and stood on a concrete slab. the kit is y up in its
#own unit, its bench seat is 2.1 of them and a bench seat is 0.44 m, so one kit unit is 14.7 game units
UNIT = 14.7
#the kit's layout opened out about its middle, a board needs a run between pieces
SPREAD = 2.8
#the slab's top over the arena floor, its edge slopes down to the dirt over the apron
SLAB_TOP = 3.0
SLAB_MARGIN = 170.0
SLAB_APRON = 90.0
SLAB_BURY = 60.0
#degrees between faces that still shade as one surface
SMOOTH = 40.0
#game units a texture tile covers
TILE = {"ply": 192.0, "boards": 192.0, "steel": 64.0, "paint": 64.0, "concrete": 256.0}
#each piece is the cluster of kit objects around its anchor. frame is what the kit's unnamed material slot becomes on the
#piece's boxes, solid the Havok material of its one collision body, size how much larger than life it stands across, along
#and up, rails the kit objects a board grinds along the top of, wears what a kit material becomes on this piece alone,
#turn a quarter turn of the piece where it stands and turns a count of them, at its place on the slab when that is not
#where the kit's layout puts it, repeat how many of the piece stand end to end as one, each starting where the last
#one's ground top ends. the ramps are twice life size: a transition tighter than
#that reads as a wall to a ride coming at it. what a board ollies onto keeps a height it can reach
PIECES = {
	"skatepark_quarter_wide": {"toe": True, "anchor": "Cube.013", "frame": "boards", "solid": "FO_HAV_MAT_WOOD", "size": (2.0, 2.0, 2.0),
		"rails": ("Cylinder.012",)},
	#across the park from the wide quarter and square to it, a board rides from one up the other and back
	"skatepark_quarter": {"toe": True, "anchor": "Cube.011", "frame": "boards", "solid": "FO_HAV_MAT_WOOD", "size": (2.0, 2.0, 2.0),
		"rails": ("Cylinder.009",), "facing": "skatepark_quarter_wide"},
	"skatepark_rollin": {"toe": True, "anchor": "Cube.007", "frame": "boards", "solid": "FO_HAV_MAT_WOOD", "size": (2.0, 2.0, 2.0),
		"rails": ("Cylinder",)},
	"skatepark_stairs": {"anchor": "Cube.005", "frame": "concrete", "solid": "FO_HAV_MAT_STONE", "size": (1.5, 1.5, 1.5),
		"rails": ("Cylinder.002", "Cube.003")},
	#the funbox and the bench give the lane between the quarters up and take the corner the quarter left
	"skatepark_funbox": {"anchor": "Cube.016", "frame": "boards", "solid": "FO_HAV_MAT_WOOD", "size": (2.0, 2.0, 1.35),
		"rails": ("Cylinder.008", "Cylinder.015"), "swap": "skatepark_quarter"},
	#the flat rails are the kit's one rail at other lengths and heights, in yellow enamel over bare steel hardware. a tap of the jump key lifts a board 40 units, so
	#all but the high one stand under that, and a rail under six metres is over before it reads as a grind
	"skatepark_rail": {"anchor": "Cube.002", "frame": "steel", "wears": {"grind": "paint"}, "solid": "FO_HAV_MAT_METAL", "size": (1.25, 4.0, 0.86),
		"rails": ("Cube.002",)},
	#low, then two in its line with gaps to hop: one run down the open side of the park
	"skatepark_rail_low": {"anchor": "Cube.002", "frame": "steel", "wears": {"grind": "paint"}, "solid": "FO_HAV_MAT_METAL", "size": (1.25, 2.95, 0.575),
		"rails": ("Cube.002",), "at": (-350.0, -450.0)},
	"skatepark_rail_gap_near": {"anchor": "Cube.002", "frame": "steel", "wears": {"grind": "paint"}, "solid": "FO_HAV_MAT_METAL", "size": (1.25, 1.68, 0.67),
		"rails": ("Cube.002",), "at": (-350.0, 180.0)},
	"skatepark_rail_gap_far": {"anchor": "Cube.002", "frame": "steel", "wears": {"grind": "paint"}, "solid": "FO_HAV_MAT_METAL", "size": (1.25, 1.68, 0.67),
		"rails": ("Cube.002",), "at": (-350.0, 620.0)},
	"skatepark_rail_high": {"anchor": "Cube.002", "frame": "steel", "wears": {"grind": "paint"}, "solid": "FO_HAV_MAT_METAL", "size": (1.25, 2.53, 1.25),
		"rails": ("Cube.002",), "at": (620.0, -900.0)},
	#square to the others, across the run out of the small quarter's corner
	"skatepark_rail_cross": {"anchor": "Cube.002", "frame": "steel", "wears": {"grind": "paint"}, "solid": "FO_HAV_MAT_METAL", "size": (1.25, 2.32, 0.765),
		"rails": ("Cube.002",), "at": (660.0, -1350.0), "turn": True},
	"skatepark_bench": {"anchor": "Cube.009", "frame": "concrete", "solid": "FO_HAV_MAT_WOOD", "size": (1.25, 1.25, 1.25),
		"rails": ("Cube.001",), "beside": "skatepark_funbox"},
	#the south yard, lines to grind the length of: a low rail of twenty metres, a concrete ledge with a steel edge down
	#each side, a rail at the main one's height and a high one, with a quarter at the east end to come back off
	"skatepark_rail_long": {"anchor": "Cube.002", "frame": "steel", "wears": {"grind": "paint"}, "solid": "FO_HAV_MAT_METAL", "size": (1.25, 2.7, 0.575),
		"rails": ("Cube.002",), "repeat": 3, "at": (1350.0, -300.0)},
	"skatepark_ledge": {"anchor": "Cube.016", "frame": "concrete", "wears": {"ramps": "concrete"}, "solid": "FO_HAV_MAT_STONE", "size": (2.0, 2.0, 1.35),
		"rails": ("Cylinder.008", "Cylinder.015"), "repeat": 4, "at": (1800.0, -300.0)},
	"skatepark_rail_mid_long": {"anchor": "Cube.002", "frame": "steel", "wears": {"grind": "paint"}, "solid": "FO_HAV_MAT_METAL", "size": (1.25, 2.7, 0.86),
		"rails": ("Cube.002",), "repeat": 2, "at": (2250.0, -300.0)},
	"skatepark_rail_high_long": {"anchor": "Cube.002", "frame": "steel", "wears": {"grind": "paint"}, "solid": "FO_HAV_MAT_METAL", "size": (1.25, 2.7, 1.25),
		"rails": ("Cube.002",), "repeat": 2, "at": (2650.0, -300.0)},
	"skatepark_quarter_east": {"toe": True, "anchor": "Cube.013", "frame": "boards", "solid": "FO_HAV_MAT_WOOD", "size": (2.0, 2.0, 2.0),
		"rails": ("Cylinder.012",), "at": (2100.0, 1230.0)},
	#the west yard: two wide quarters facing each other as a half pipe, a long rail and a wide spine running south from
	#it, and a quarter across the south end to turn round on
	"skatepark_half_west": {"toe": True, "anchor": "Cube.013", "frame": "boards", "solid": "FO_HAV_MAT_WOOD", "size": (2.0, 2.0, 2.0),
		"rails": ("Cylinder.012",), "turns": 2, "at": (300.0, -3300.0)},
	"skatepark_half_east": {"toe": True, "anchor": "Cube.013", "frame": "boards", "solid": "FO_HAV_MAT_WOOD", "size": (2.0, 2.0, 2.0),
		"rails": ("Cylinder.012",), "at": (300.0, -2250.0)},
	"skatepark_rail_run": {"anchor": "Cube.002", "frame": "steel", "wears": {"grind": "paint"}, "solid": "FO_HAV_MAT_METAL", "size": (1.25, 2.7, 0.765),
		"rails": ("Cube.002",), "repeat": 3, "turns": 1, "at": (1900.0, -1800.0)},
	"skatepark_spine": {"toe": True, "anchor": "Cube.007", "frame": "boards", "solid": "FO_HAV_MAT_WOOD", "size": (4.0, 2.0, 2.0),
		"rails": ("Cylinder",), "at": (1750.0, -2750.0)},
	"skatepark_quarter_south": {"toe": True, "anchor": "Cube.013", "frame": "boards", "solid": "FO_HAV_MAT_WOOD", "size": (2.0, 2.0, 2.0),
		"rails": ("Cylinder.012",), "turns": 3, "at": (2880.0, -2700.0)},
}
#game units between a piece and the one it stands beside
BESIDE = 120.0
#game units a ramp's toe sits under the slab's top, a board's wheels are under two units across
TOE_UNDER = 0.3
#game units along a rail between the heights its top is read at, and how far off straight a run of them may be
RIDGE_STEP = 6.0
RIDGE_BEND = 2.0
#the shortest run of a rail's top kept as a rail, and the steepest as rise over run
RAIL_SHORTEST = 36.0
RAIL_STEEPEST = 0.75
#game units of open height under a bar or a seat that a board rolls into
UNDER_CLEAR = 4.0
#game units the walls under one may stray from straight between the stations kept
UNDER_BEND = 0.3
#game units inside an object's ends that what stands under them is read at
UNDER_INSET = 1.0
#game units between the heights under an object that are looked across at, and the depth of its top that gives its middle
UNDER_RISE = 1.0
UNDER_CROWN = 2.0
SLAB = "skatepark_slab"
KIT_MATERIAL = {"ramps": "ply", "grind": "steel", "hardware": "steel"}
#kit objects thinner than this are screw heads and bolts, drawn and not collided with
DETAIL = 0.05
TEXTURES = {
	"stationwoodply.dds": "textures\\architecture\\trainstation\\stationwoodply.dds",
	"stationwoodply_n.dds": "textures\\architecture\\trainstation\\stationwoodply_n.dds",
	"boards.dds": "textures\\architecture\\wood shack\\boards.dds",
	"boards_n.dds": "textures\\architecture\\wood shack\\boards_n.dds",
	"skatepark_steel.dds": "textures\\drivables\\skatepark\\skatepark_steel.dds",
	"skatepark_steel_n.dds": "textures\\drivables\\skatepark\\skatepark_steel_n.dds",
	"skatepark_rail.dds": "textures\\drivables\\skatepark\\skatepark_rail.dds",
	"skatepark_rail_n.dds": "textures\\drivables\\skatepark\\skatepark_rail_n.dds",
	"concreteslab01.dds": "textures\\architecture\\wasteland\\concreteslab01.dds",
	"concreteslab01_n.dds": "textures\\architecture\\wasteland\\concreteslab01_n.dds",
}


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--meshes", required=True)
	parser.add_argument("--work", required=True)
	return parser.parse_args(values)


def read_kit(path):
	"""the kit's objects: name, faces as (kit material, vertex indices), and the shared vertex list. the download is a zip
	holding a zip holding one obj"""
	data = open(path, "rb").read()
	while data[:2] == b"PK":
		archive = zipfile.ZipFile(io.BytesIO(data))
		names = [n for n in archive.namelist() if n.lower().endswith((".obj", ".zip"))]
		target = next((n for n in names if n.lower().endswith(".obj")), names[0])
		data = archive.read(target)
	vertices, objects, current, material = [], [], None, ""
	for line in data.decode("utf-8", "replace").splitlines():
		parts = line.split()
		if not parts:
			continue
		if parts[0] == "v":
			vertices.append(tuple(float(v) for v in parts[1:4]))
		elif parts[0] == "o":
			current = {"name": parts[1], "faces": []}
			objects.append(current)
			material = ""
		elif parts[0] == "usemtl":
			material = parts[1] if len(parts) > 1 else ""
		elif parts[0] == "f" and current is not None:
			current["faces"].append((material, [int(p.split("/")[0]) - 1 for p in parts[1:]]))
	return vertices, [o for o in objects if o["faces"]]


def box_of(points):
	return [(min(p[k] for p in points), max(p[k] for p in points)) for k in range(3)]


def clusters(vertices, objects):
	"""objects whose boxes touch belong to one piece"""
	boxes = [box_of([vertices[i] for _, face in o["faces"] for i in face]) for o in objects]
	parent = list(range(len(objects)))

	def find(i):
		while parent[i] != i:
			parent[i] = parent[parent[i]]
			i = parent[i]
		return i
	for i in range(len(objects)):
		for j in range(i):
			if all(boxes[i][k][0] - 0.35 <= boxes[j][k][1] and boxes[j][k][0] - 0.35 <= boxes[i][k][1] for k in range(3)):
				parent[find(i)] = find(j)
	groups = {}
	for i in range(len(objects)):
		groups.setdefault(find(i), []).append(i)
	return [([objects[i] for i in group], [boxes[i] for i in group]) for group in groups.values()]


def sub(a, b):
	return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def cross(a, b):
	return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def unit(v):
	length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
	return (v[0] / length, v[1] / length, v[2] / length) if length > 1e-9 else None


def fan(points):
	"""a flat many-sided face cut into triangles by Blender's own filler. the kit's faces are Blender's: ramp sides and stair
	profiles are not convex, and some run out and back along an edge or loop back to cut a strip out of themselves"""
	normal = [0.0, 0.0, 0.0]
	for a, b in zip(points, points[1:] + points[:1]):
		normal[0] += (a[1] - b[1]) * (a[2] + b[2])
		normal[1] += (a[2] - b[2]) * (a[0] + b[0])
		normal[2] += (a[0] - b[0]) * (a[1] + b[1])
	whole = math.sqrt(sum(n * n for n in normal)) * 0.5
	if whole < 1e-6:
		return []
	out, filled = [], 0.0
	for a, b, c in tessellate_polygon([[Vector(p) for p in points]]):
		tri = (points[a], points[b], points[c])
		facing = cross(sub(tri[1], tri[0]), sub(tri[2], tri[0]))
		size = math.sqrt(sum(n * n for n in facing)) * 0.5
		if size < 1e-9:
			continue
		if sum(facing[k] * normal[k] for k in range(3)) < 0:
			tri = (tri[0], tri[2], tri[1])
		out.append(tri)
		filled += size
	if abs(filled - whole) > 0.02 * whole + 1e-3:
		raise RuntimeError(f"a {len(points)} sided face of {whole:.2f} filled as {filled:.2f}: {points}")
	return out


def facing_out(triangles):
	"""one kit object's triangles wound to face out of it, and whether it is a closed shell with an outside to face. the
	kit is drawn two-sided and some of its faces, a stair bank's slope among them, face inward, which the game does not draw"""
	mesh, corners_of, faces = bmesh.new(), {}, []
	for tri in triangles:
		corners = []
		for p in tri:
			key = (round(p[0], 2), round(p[1], 2), round(p[2], 2))
			if key not in corners_of:
				corners_of[key] = mesh.verts.new(p)
			corners.append(corners_of[key])
		try:
			faces.append(mesh.faces.new(corners) if len(set(corners)) == 3 else None)
		except ValueError:
			faces.append(None)
	bmesh.ops.recalc_face_normals(mesh, faces=[face for face in faces if face])
	out = [tuple(tuple(v.co) for v in face.verts) if face else tri for tri, face in zip(triangles, faces)]
	closed = all(face for face in faces) and all(len(edge.link_faces) == 2 for edge in mesh.edges)
	mesh.free()
	return out, closed


def shaded(triangles, tile):
	"""triangles into loop_object data: vertices split where faces meet sharper than SMOOTH so the rest shades round, uvs
	laid along each face's flattest axis at one tile to tile game units"""
	normals, by_place = [], {}
	for index, tri in enumerate(triangles):
		weighted = cross(sub(tri[1], tri[0]), sub(tri[2], tri[0]))
		normals.append((unit(weighted), weighted))
		if normals[-1][0] is None:
			continue
		for p in tri:
			by_place.setdefault((round(p[0], 2), round(p[1], 2), round(p[2], 2)), []).append(index)
	limit = math.cos(math.radians(SMOOTH))
	vertices, faces, uvs, seen = [], [], [], {}
	for index, tri in enumerate(triangles):
		normal = normals[index][0]
		if normal is None:
			continue
		flat = max(range(3), key=lambda k: abs(normal[k]))
		axes = [k for k in range(3) if k != flat]
		corners = []
		for p in tri:
			blend = [0.0, 0.0, 0.0]
			for other in by_place[(round(p[0], 2), round(p[1], 2), round(p[2], 2))]:
				n, w = normals[other]
				if n[0] * normal[0] + n[1] * normal[1] + n[2] * normal[2] >= limit:
					blend = [blend[k] + w[k] for k in range(3)]
			smooth = unit(blend) or normal
			uv = (p[axes[0]] / tile, p[axes[1]] / tile)
			key = (round(p[0], 2), round(p[1], 2), round(p[2], 2), round(smooth[0], 1), round(smooth[1], 1), round(smooth[2], 1),
				flat, round(uv[0], 3), round(uv[1], 3))
			if key not in seen:
				seen[key] = len(vertices)
				vertices.append(p)
				uvs.append(uv)
			corners.append(seen[key])
		if len(set(corners)) == 3:
			faces.append(tuple(corners))
	return vertices, faces, uvs


def welded(triangles):
	"""triangles sharing their corners, for a collision mesh"""
	vertices, faces, seen = [], [], {}
	for tri in triangles:
		corners = []
		for p in tri:
			key = (round(p[0], 1), round(p[1], 1), round(p[2], 1))
			if key not in seen:
				seen[key] = len(vertices)
				vertices.append(p)
			corners.append(seen[key])
		if len(set(corners)) == 3:
			faces.append(tuple(corners))
	return vertices, faces, [(0.0, 0.0)] * len(vertices)


def slab(lo, hi):
	"""the pad the park stands on: a flat top, an apron sloping to just under the dirt, walls on down"""
	x0, y0, x1, y1 = lo[0], lo[1], hi[0], hi[1]
	inner = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
	outer = [(x0 - SLAB_APRON, y0 - SLAB_APRON), (x1 + SLAB_APRON, y0 - SLAB_APRON), (x1 + SLAB_APRON, y1 + SLAB_APRON),
		(x0 - SLAB_APRON, y1 + SLAB_APRON)]
	top = [(x, y, SLAB_TOP) for x, y in inner]
	edge = [(x, y, -6.0) for x, y in outer]
	foot = [(x, y, -SLAB_BURY) for x, y in outer]
	triangles = [(top[0], top[1], top[2]), (top[0], top[2], top[3])]
	for i in range(4):
		j = (i + 1) % 4
		triangles += [(top[i], edge[i], edge[j]), (top[i], edge[j], top[j]), (edge[i], foot[i], foot[j]), (edge[i], foot[j], edge[j])]
	return triangles


def ridge(triangles):
	"""the line along the top of a long object as a run of straight pieces: the highest point of its surface at each step
	along its longer ground axis, then only the corners kept. posts and feet under a bar stay out of it"""
	points = [p for tri in triangles for p in tri]
	(x0, x1), (y0, y1), _ = box_of(points)
	axis = 0 if x1 - x0 >= y1 - y0 else 1
	other = 1 - axis
	lo, hi = (x0, x1) if axis == 0 else (y0, y1)
	steps = max(2, int(round((hi - lo) / RIDGE_STEP)))
	stations = [lo + (hi - lo) * i / steps for i in range(steps + 1)]
	tops = [None] * len(stations)
	for tri in triangles:
		for a, b in ((tri[0], tri[1]), (tri[1], tri[2]), (tri[2], tri[0])):
			if a[axis] > b[axis]:
				a, b = b, a
			for index, station in enumerate(stations):
				if station < a[axis] - 1e-4 or station > b[axis] + 1e-4:
					continue
				t = (station - a[axis]) / (b[axis] - a[axis]) if b[axis] - a[axis] > 1e-6 else 0.0
				z = a[2] + (b[2] - a[2]) * t
				if tops[index] is None or z > tops[index][1]:
					tops[index] = (a[other] + (b[other] - a[other]) * t, z)
	found = [(station, *top) for station, top in zip(stations, tops) if top]
	#a rail runs straight on the ground plan, down the middle of its top
	across = sorted(sample[1] for sample in found)[len(found) // 2]
	line = [(station, across, z) for station, _, z in found]

	def corners(first, last):
		#the sample furthest off the straight run between two kept ones, kept in turn while it is off by more than RIDGE_BEND
		a, b = line[first], line[last]
		worst, where = 0.0, None
		for index in range(first + 1, last):
			t = (line[index][0] - a[0]) / (b[0] - a[0])
			off = max(abs(line[index][k] - (a[k] + (b[k] - a[k]) * t)) for k in (1, 2))
			if off > worst:
				worst, where = off, index
		return [first] if worst <= RIDGE_BEND else corners(first, where) + corners(where, last)
	kept = corners(0, len(line) - 1) + [len(line) - 1]
	ends = [[line[i][0], line[i][1], line[i][2]] if axis == 0 else [line[i][1], line[i][0], line[i][2]] for i in kept]
	runs = [[ends[i], ends[i + 1]] for i in range(len(ends) - 1)]
	#a post, a foot plate and the drop off a bar's end are not ground along
	return [[a, b] for a, b in runs
		if math.hypot(b[0] - a[0], b[1] - a[1]) >= RAIL_SHORTEST and abs(b[2] - a[2]) <= RAIL_STEEPEST * math.hypot(b[0] - a[0], b[1] - a[1])]


def section(triangles, axis, station):
	"""where triangles cross the upright plane at a station along an axis, as runs of (across, height)"""
	other = 1 - axis
	cuts = []
	for tri in triangles:
		side = [p[axis] - station for p in tri]
		if min(side) > 0 or max(side) < 0:
			continue
		ends = []
		for i in range(3):
			j = (i + 1) % 3
			if (side[i] <= 0) != (side[j] <= 0):
				w = side[i] / (side[i] - side[j])
				ends.append((tri[i][other] + (tri[j][other] - tri[i][other]) * w, tri[i][2] + (tri[j][2] - tri[i][2]) * w))
		if len(ends) == 2:
			cuts.append(ends)
	return cuts


def under(triangles, solid):
	"""collision triangles closing what is open under a bar or a seat: a wall down each of its sides over every height a
	board could roll in at, and across the ends. solid is everything the piece collides with, the object included. a
	rider's legs do not pass under what the board grinds, the board alone would, and a jump from under there wedges it"""
	(x0, x1), (y0, y1), _ = box_of([p for tri in triangles for p in tri])
	axis = 0 if x1 - x0 >= y1 - y0 else 1
	lo, hi = (x0, x1) if axis == 0 else (y0, y1)
	steps = max(2, int(round((hi - lo) / RIDGE_STEP)))
	stations = [lo + (hi - lo) * i / steps for i in range(steps + 1)]
	(sx0, sx1), (sy0, sy1), _ = box_of([p for tri in solid for p in tri])
	reach = math.hypot(sx1 - sx0, sy1 - sy0)
	point = lambda station, across, z: [station, across, z] if axis == 0 else [across, station, z]
	#bottom, top and the two sides of what is open under the object at each station
	open_at = []
	for station in stations:
		#read a little inside the object's ends, its end faces lie in the plane there
		inside = min(max(station, lo + UNDER_INSET), hi - UNDER_INSET)
		own, every = section(triangles, axis, inside), section(solid, axis, inside)
		gap = None
		if own:
			high = max(z for cut in own for _, z in cut)
			crown = [u for cut in own for u, z in cut if z >= high - UNDER_CROWN]
			centre = (min(crown) + max(crown)) / 2
			free = []
			height = UNDER_RISE
			while height < high - UNDER_RISE:
				#level with the ground across the object: open unless something solid stands each way
				stands = [False, False]
				for (u0, z0), (u1, z1) in every:
					if z0 == z1 or (z0 - height) * (z1 - height) > 0:
						continue
					u = u0 + (u1 - u0) * (height - z0) / (z1 - z0) - centre
					if abs(u) <= reach:
						stands[0 if u <= 0 else 1] = True
						if abs(u) < 1e-3:
							stands = [True, True]
				if not all(stands):
					free.append(height)
				height += UNDER_RISE
			if free:
				bottom, top = max(0.0, free[0] - UNDER_RISE), free[-1] + UNDER_RISE
				over = [u for cut in own for u, z in cut if z >= top - UNDER_RISE] or crown
				if top - bottom > UNDER_CLEAR:
					gap = (bottom, top, min(over), max(over))
		open_at.append(gap)
	walls = []
	index = 0
	while index < len(stations):
		if not open_at[index]:
			index += 1
			continue
		first = index
		while index + 1 < len(stations) and open_at[index + 1]:
			index += 1
		last = index
		index += 1
		values = [open_at[i] for i in range(first, last + 1)]
		#a run reaches the post or the foot at each of its ends, where the gap closes
		if first > 0:
			first -= 1
			values.insert(0, values[0])
		if last < len(stations) - 1:
			last += 1
			values.append(values[-1])
		if len(values) < 2:
			continue
		kept = [0]
		while kept[-1] < len(values) - 1:
			start, end = kept[-1], kept[-1] + 1
			while end + 1 < len(values) and all(
					abs(values[j][k] - (values[start][k] + (values[end + 1][k] - values[start][k]) * (j - start) / (end + 1 - start))) <= UNDER_BEND
					for j in range(start + 1, end + 1) for k in range(4)):
				end += 1
			kept.append(end)
		for a, b in zip(kept, kept[1:]):
			sa, sb, va, vb = stations[first + a], stations[first + b], values[a], values[b]
			for side in (2, 3):
				corners = [point(sa, va[side], va[0]), point(sb, vb[side], vb[0]), point(sb, vb[side], vb[1]), point(sa, va[side], va[1])]
				walls += [(corners[0], corners[1], corners[2]), (corners[0], corners[2], corners[3])]
		for end, value in ((first, values[0]), (last, values[-1])):
			corners = [point(stations[end], value[2], value[0]), point(stations[end], value[3], value[0]),
				point(stations[end], value[3], value[1]), point(stations[end], value[2], value[1])]
			walls += [(corners[0], corners[1], corners[2]), (corners[0], corners[2], corners[3])]
	return walls


def outward(obj):
	select_only([obj], obj)
	bpy.ops.object.mode_set(mode="EDIT")
	bpy.ops.mesh.select_all(action="SELECT")
	bpy.ops.mesh.normals_make_consistent(inside=False)
	bpy.ops.object.mode_set(mode="OBJECT")
	return obj


def visual(name, triangles, key, materials, root):
	obj = loop_object(name, shaded(triangles, TILE[key]), materials[key], root, 1.0)
	for poly in obj.data.polygons:
		poly.use_smooth = True
	obj.nif_object.flags = 0x8000E
	return obj


def collision(name, triangles, havok, root, consistent=True):
	obj = loop_object(f"{name}Collision", welded(triangles), None, root, 1.0)
	fixed_collision(outward(obj) if consistent else obj)
	obj.data.materials.clear()
	obj.data.materials.append(bpy.data.materials.get(havok) or bpy.data.materials.new(havok))
	return obj


def bounds(objects):
	points = [obj.matrix_world @ v.co for obj in objects for v in obj.data.vertices]
	return [[min(p[i] for p in points) for i in range(3)], [max(p[i] for p in points) for i in range(3)]]


def clear_scene():
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	for block in list(bpy.data.meshes) + list(bpy.data.materials) + list(bpy.data.images):
		if block.users == 0:
			if isinstance(block, bpy.types.Mesh): bpy.data.meshes.remove(block)
			elif isinstance(block, bpy.types.Material): bpy.data.materials.remove(block)
			else: bpy.data.images.remove(block)


def make_materials(texture):
	return {
		"ply": make_material("skatepark_ply", texture("stationwoodply.dds"), texture("stationwoodply_n.dds")),
		"boards": make_material("skatepark_boards", texture("boards.dds"), texture("boards_n.dds")),
		"steel": make_material("skatepark_steel", texture("skatepark_steel.dds"), texture("skatepark_steel_n.dds")),
		"paint": make_material("skatepark_paint", texture("skatepark_rail.dds"), texture("skatepark_rail_n.dds")),
		"concrete": make_material("skatepark_concrete", texture("concreteslab01.dds"), texture("concreteslab01_n.dds")),
	}


def main():
	args = parse_args()
	os.makedirs(args.work, exist_ok=True)
	build_mega_ramps.TEXTURES.update(TEXTURES)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0
	texture = lambda name: os.path.join(args.textures, name)
	vertices, objects = read_kit(args.source)
	groups = clusters(vertices, objects)
	everything = box_of(vertices)
	middle = ((everything[0][0] + everything[0][1]) / 2, (everything[2][0] + everything[2][1]) / 2)
	report, placed = {}, []
	for name, spec in PIECES.items():
		group, boxes = next(g for g in groups if any(o["name"] == spec["anchor"] for o in g[0]))
		span = [(min(b[k][0] for b in boxes), max(b[k][1] for b in boxes)) for k in range(3)]
		centre = ((span[0][0] + span[0][1]) / 2, (span[2][0] + span[2][1]) / 2)
		#kit x, y up, z into game x, y, z with the piece's footprint centred on its origin and the kit's ground at 0
		sx, sy, sz = spec["size"]
		turns = spec.get("turns", 1 if spec.get("turn") else 0) % 4
		copies = spec.get("repeat", 1)
		#the pieces of a run butt where the first ground object's top ends, a rail's feet reach past its bar
		first = next(o for o in group if o["name"] == spec["rails"][0])
		crown = [vertices[i] for _, face in first["faces"] for i in face]
		crown = [p[2] for p in crown if p[1] >= max(q[1] for q in crown) - 0.02]
		pitch = (max(crown) - min(crown)) * UNIT * sy

		def local(v, copy=0):
			x, y = (v[0] - centre[0]) * UNIT * sx, -(v[2] - centre[1]) * UNIT * sy + (copy - (copies - 1) / 2) * pitch
			for _ in range(turns):
				x, y = -y, x
			return (x, y, v[1] * UNIT * sz)
		by_material, solid, found, ground, bodies = {}, [], 0, {}, {}
		for obj, box in zip(group, boxes):
			found += obj["name"] in spec["rails"]
			detail = min(box[k][1] - box[k][0] for k in range(3)) < DETAIL or obj["name"].startswith("Sphere")
			for copy in range(copies):
				cut = [(material, tri) for material, face in obj["faces"] for tri in fan([local(vertices[i], copy) for i in face])]
				if obj["name"] in spec["rails"]:
					ground.setdefault(obj["name"], []).extend(tri for _, tri in cut)
				turned, closed = facing_out([tri for _, tri in cut])
				if not detail:
					bodies.setdefault(obj["name"], []).extend(turned)
				for (material, _), tri in zip(cut, turned):
					key = spec.get("wears", {}).get(material) or KIT_MATERIAL.get(material) or (spec["frame"] if obj["name"].startswith("Cube") else "steel")
					by_material.setdefault(key, []).append(tri)
					if not closed:
						#a sheet or a screw head has no inside to face out of, it is drawn from both sides
						by_material[key].append((tri[0], tri[2], tri[1]))
					if not detail:
						solid.append(tri)
		rails = [run for triangles in ground.values() for run in ridge(triangles)]
		closed_under = 0
		for kit_name, triangles in bodies.items():
			if kit_name in spec["rails"]:
				walls = under(triangles, [tri for each in bodies.values() for tri in each])
				closed_under += len(walls)
				solid += walls
		clear_scene()
		materials = make_materials(texture)
		root = bpy.data.objects.new(name, None)
		bpy.context.scene.collection.objects.link(root)
		shapes = [visual(f"{name}{key.capitalize()}", triangles, key, materials, root) for key, triangles in sorted(by_material.items())]
		body = collision(name, solid, spec["solid"], root)
		write_nif(name, args)
		#a ramp's toe is a lip of its sheet over its own underside, the piece sinks until the sheet leaves the slab's top
		sink = 0.0
		if spec.get("toe"):
			anchor = next(o for o in group if o["name"] == spec["anchor"])
			heights = sorted({round(vertices[i][1], 3) for _, face in anchor["faces"] for i in face})
			sink = heights[1] * UNIT * sz + TOE_UNDER
		position = [(centre[0] - middle[0]) * UNIT * SPREAD, -(centre[1] - middle[1]) * UNIT * SPREAD, SLAB_TOP - sink]
		if "at" in spec:
			position[:2] = spec["at"]
		report[name] = {
			"bounds": bounds(shapes),
			"position": position,
			"shapes": sorted(by_material),
			"havok": spec["solid"],
			"visual_triangles": sum(count_triangles(obj) for obj in shapes),
			"collision_triangles": count_triangles(body),
			"rails": rails,
			"under_triangles": closed_under,
			"sink": sink,
		}
		if found != len(spec["rails"]):
			raise RuntimeError(f"{name}: {found} of {len(spec['rails'])} rails found in the kit")
		lo, hi = report[name]["bounds"]
		placed.append(((position[0] + lo[0], position[1] + lo[1]), (position[0] + hi[0], position[1] + hi[1])))
	#the kit's layout stands its quarters at opposite ends and out of line. the facing one moves across to the other's
	#middle, the piece that was in its lane takes the corner it left, and the bench stands beside that
	kit_place = {name: list(entry["position"]) for name, entry in report.items()}
	for name, spec in PIECES.items():
		if "facing" in spec:
			report[name]["position"][0] = kit_place[spec["facing"]][0]
		if "swap" in spec:
			report[name]["position"][:2] = kit_place[spec["swap"]][:2]
	for name, spec in PIECES.items():
		if "beside" in spec:
			other = report[spec["beside"]]
			report[name]["position"][0] = other["position"][0]
			report[name]["position"][1] = other["position"][1] + other["bounds"][0][1] - report[name]["bounds"][1][1] - BESIDE
	placed = [((entry["position"][0] + entry["bounds"][0][0], entry["position"][1] + entry["bounds"][0][1]),
		(entry["position"][0] + entry["bounds"][1][0], entry["position"][1] + entry["bounds"][1][1])) for entry in report.values()]
	lo = (min(p[0][0] for p in placed) - SLAB_MARGIN, min(p[0][1] for p in placed) - SLAB_MARGIN)
	hi = (max(p[1][0] for p in placed) + SLAB_MARGIN, max(p[1][1] for p in placed) + SLAB_MARGIN)
	origin = ((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2)
	triangles = slab((lo[0] - origin[0], lo[1] - origin[1]), (hi[0] - origin[0], hi[1] - origin[1]))
	clear_scene()
	materials = make_materials(texture)
	root = bpy.data.objects.new(SLAB, None)
	bpy.context.scene.collection.objects.link(root)
	shapes = [visual(f"{SLAB}Concrete", triangles, "concrete", materials, root)]
	body = collision(SLAB, triangles, "FO_HAV_MAT_STONE", root, consistent=False)
	write_nif(SLAB, args)
	report[SLAB] = {
		"bounds": bounds(shapes),
		"position": [origin[0], origin[1], 0.0],
		"shapes": ["concrete"],
		"havok": "FO_HAV_MAT_STONE",
		"visual_triangles": count_triangles(shapes[0]),
		"collision_triangles": count_triangles(body),
		"rails": [],
		"sink": 0.0,
	}
	report_path = os.path.join(args.work, "build_report.json")
	with open(report_path, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
