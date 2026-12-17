#!/usr/bin/env python3
"""Glaze every window of the Highwayman.

The source model has a whole windscreen and nothing in its side or rear
openings. The openings are measured off the built one-body model: a depth map
from each side and from the rear finds the cells the shell leaves open, the
frame cells round them give the glass line. Side glass stands in the roof rail's
channel and drops into the body below the belt line, the rear window runs from
the deck lip up under the roof edge. Each side is cut on the door's rear shut
line: the pane ahead of it hangs under the door node and swings with it, the
pane behind it stays with the body.

All six panes wear one dusty sheet. The windscreen keeps its shape and takes
the sheet's wiped cell, the others take the plain cell, laid out so the dust
sits a fixed width in from every frame whatever the pane's size."""

import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED="0"))

import numpy as np
from PIL import Image
from pyffi.formats.nif import NifFormat as N
from scipy import ndimage

from build_highwayman_bonnet import copy_properties
from build_highwayman_lamps import ATLAS, MESHES, fill, load, texconv
from split_highwayman_door import DOOR_PLANES, HINGES


MODEL = MESHES / "highwayman_onebody.nif"
PREFIX = "textures\\drivables\\"
SHEET = "highwayman_pane"
WINDSCREEN = "HighwaymanGlassFront"
DOOR_PANES = {1: ("HighwaymanGlassLeft", "DoorFL"), -1: ("HighwaymanGlassRight", "DoorFR")}
FIXED_PANES = {1: "HighwaymanGlassRearLeft", -1: "HighwaymanGlassRearRight"}
REAR_PANE = "HighwaymanGlassRear"
#drawn shapes that are no part of the shell
SKIP = ("Glass", "Dirt", "Glow", "Cone", "Dead")
SHELL = "HighwaymanBody0"
PITCH = 0.5
SIDE_X, SIDE_Z = (-92.0, 40.0), (78.0, 118.0)
REAR_Y, REAR_Z = (-72.0, 72.0), (78.0, 118.0)
#a shell cell this far in from the side is the cabin showing, not the frame
CABIN_Y = 50.0
REAR_DEEP, REAR_REACH = 8.0, 20.0
#glass stands this far inside the rail's outer face, and this far clear of what the cabin pushes at it
RAIL_INSET, CLEAR = 0.6, 0.3
BELOW_BELT, INTO_RAIL, INTO_PILLAR = 2.7, 1.2, 2.0
SHUT_REACH = 20.0
CORNER_TUCK = 0.3
CORNER_X = 30.0
REAR_UNDER, REAR_BELOW, REAR_SIDE = 0.8, 1.8, 1.5
#the dust band's width on the glass, and the column pitch
BAND, STEP = 5.0, 6.0
SIZE = 512
WINDSCREEN_CELL = (0, 0, 512, 256)
PANE_CELL = (0, 256, 256, 256)
CELL_PAD = 4
TINT = np.array((66, 121, 148), np.float32) / 255
DUST = np.array((150, 134, 108), np.float32) / 255
CLEAR_ALPHA, DUST_ALPHA = 0.2, 0.52
SEED = 23


def body_node(model):
	return next(b for b in model.roots[0].tree() if isinstance(b, N.NiNode) and b.name == b"Body")


def shell(model):
	body = body_node(model)
	triangles, outer = [], []
	for block in body.tree():
		if not isinstance(block, N.NiTriBasedGeom) or not block.data or not block.data.num_vertices:
			continue
		name = block.name.decode()
		if any(word in name for word in SKIP) or block.flags & 1:
			continue
		matrix = np.array(block.get_transform(body).as_list())
		points = np.array([v.as_list() for v in block.data.vertices]) @ matrix[:3, :3] + matrix[3, :3]
		faces = points[np.array(list(block.data.get_triangles()))]
		triangles.append(faces)
		outer.append(np.full(len(faces), name.startswith(SHELL)))
	return np.concatenate(triangles), np.concatenate(outer)


def depth(triangles, axis, sign, across, low, high):
	#the nearest surface seen from sign * infinity along axis, as sign * coordinate
	(u0, z0), (u1, z1) = low, high
	width, height = round((u1 - u0) / PITCH), round((z1 - z0) / PITCH)
	near = np.full((height, width), -np.inf, np.float32)
	points = np.stack([(triangles[..., across] - u0) / PITCH, (triangles[..., 2] - z0) / PITCH, sign * triangles[..., axis]], -1)
	inside = (points[..., 0].max(1) >= 0) & (points[..., 0].min(1) <= width) & (points[..., 1].max(1) >= 0) & (points[..., 1].min(1) <= height)
	for a, b, c in points[inside]:
		x0, x1 = max(int(np.floor(min(a[0], b[0], c[0]))), 0), min(int(np.ceil(max(a[0], b[0], c[0]))), width - 1)
		y0, y1 = max(int(np.floor(min(a[1], b[1], c[1]))), 0), min(int(np.ceil(max(a[1], b[1], c[1]))), height - 1)
		area = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
		if x1 < x0 or y1 < y0 or abs(area) < 1e-9:
			continue
		xs, ys = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
		first = ((b[1] - c[1]) * (xs - c[0]) + (c[0] - b[0]) * (ys - c[1])) / area
		second = ((c[1] - a[1]) * (xs - c[0]) + (a[0] - c[0]) * (ys - c[1])) / area
		third = 1 - first - second
		value = first * a[2] + second * b[2] + third * c[2]
		window = near[y0:y1 + 1, x0:x1 + 1]
		better = (first >= -1e-6) & (second >= -1e-6) & (third >= -1e-6) & (value > window)
		window[better] = value[better]
	return near


def smooth(values, width=9):
	return ndimage.gaussian_filter1d(ndimage.median_filter(values, width, mode="reflect"), width / 4, mode="nearest")


def edge(distance, hidden, span):
	#sheet coordinate across a pane: the dust band lies between the hidden rim and BAND in from the frame
	band = min(BAND, span / 2 - 0.5)
	return 0.25 * np.clip((distance + hidden) / (band + hidden), 0, 1)


def across(position, low, high, hidden_low, hidden_high):
	span = high - low
	band = min(BAND, span / 2 - 0.5)
	if position <= low + band:
		return float(edge(position - low, hidden_low, span))
	if position >= high - band:
		return 1 - float(edge(high - position, hidden_high, span))
	return 0.25 + 0.5 * (position - low - band) / (span - 2 * band)


def stations(low, high, hidden_low, hidden_high, count=None):
	span = high - low
	band = min(BAND, span / 2 - 0.5)
	inner = np.linspace(low + band, high - band, count or max(int(np.ceil((span - 2 * band) / STEP)), 1) + 1)
	marks = [low - hidden_low] if hidden_low else []
	marks += [low, *inner, high]
	if hidden_high:
		marks.append(high + hidden_high)
	return np.array(marks)


def cell_uv(u, v, cell):
	left, top, width, height = cell
	return (left + CELL_PAD + u * (width - 2 * CELL_PAD)) / SIZE, (top + CELL_PAD + v * (height - 2 * CELL_PAD)) / SIZE


def sheet_mesh(grid, normals, uvs):
	#a grid of points as a pane with a face each way, the game draws one side of a triangle
	rows, columns = grid.shape[:2]
	index = np.arange(rows * columns).reshape(rows, columns)
	a, b, c, d = index[:-1, :-1].ravel(), index[:-1, 1:].ravel(), index[1:, 1:].ravel(), index[1:, :-1].ravel()
	faces = np.concatenate([np.stack([a, b, c], 1), np.stack([a, c, d], 1)])
	points, normals, uvs = grid.reshape(-1, 3), normals.reshape(-1, 3), uvs.reshape(-1, 2)
	facing = np.cross(points[faces[:, 1]] - points[faces[:, 0]], points[faces[:, 2]] - points[faces[:, 0]])
	wrong = np.einsum("ij,ij->i", facing, normals[faces[:, 0]]) < 0
	faces[wrong] = faces[wrong][:, ::-1]
	count = len(points)
	return (np.concatenate([points, points]), np.concatenate([normals, -normals]), np.concatenate([uvs, uvs]),
		np.concatenate([faces, faces[:, ::-1] + count]))


def side_panes(triangles, flags, side):
	near = depth(triangles[flags], 1, side, 0, (SIDE_X[0], SIDE_Z[0]), (SIDE_X[1], SIDE_Z[1]))
	cabin = depth(triangles[~flags], 1, side, 0, (SIDE_X[0], SIDE_Z[0]), (SIDE_X[1], SIDE_Z[1]))
	xs = SIDE_X[0] + (np.arange(near.shape[1]) + 0.5) * PITCH
	zs = SIDE_Z[0] + (np.arange(near.shape[0]) + 0.5) * PITCH
	frame = near > CABIN_Y
	labels, count = ndimage.label(~frame)
	#the sky above the car and the road under it reach the edge of the map, a window does not
	edges = set(labels[0]) | set(labels[-1]) | set(labels[:, 0]) | set(labels[:, -1])
	windows = np.isin(labels, [label for label in range(1, count + 1) if label not in edges and (labels == label).sum() * PITCH ** 2 > 100])
	columns = np.nonzero(windows.any(0))[0]
	first, last = columns[0], columns[-1]
	low = np.full(near.shape[1], np.nan)
	high = np.full(near.shape[1], np.nan)
	rail = np.full(near.shape[1], np.nan)
	for column in columns:
		rows = np.nonzero(windows[:, column])[0]
		low[column], high[column] = zs[rows[0]] - PITCH / 2, zs[rows[-1]] + PITCH / 2
		above = near[rows[-1] + 1:rows[-1] + 1 + round(INTO_RAIL / PITCH), column]
		assert frame[rows[-1] + 1:rows[-1] + 1 + round(INTO_RAIL / PITCH), column].all(), (side, xs[column])
		rail[column] = above.min()
	#a bar across the opening leaves columns with no reading
	known = ~np.isnan(low)
	span = np.arange(first, last + 1)
	low, high, rail = (smooth(np.interp(span, np.nonzero(known)[0], values[known])) for values in (low, high, rail))
	#what the cabin holds up against the glass line, anything past the rail is outside the car
	held = np.where(windows[:, first:last + 1] & (cabin[:, first:last + 1] > CABIN_Y) & (cabin[:, first:last + 1] < rail), cabin[:, first:last + 1], -np.inf).max(0)
	plane = rail - RAIL_INSET
	reach = 2 * round(STEP / PITCH) + 1
	plane = np.maximum(plane, ndimage.gaussian_filter1d(np.maximum(ndimage.maximum_filter1d(held, reach) + CLEAR, plane), reach / 4, mode="nearest"))
	pushed = held[np.isfinite(held)]
	assert (plane < rail - 0.1).all(), (side, float((rail - plane).min()))
	start, end = xs[first] - PITCH / 2, xs[last] + PITCH / 2
	#the door's rear shut line at the belt
	a, b, c = DOOR_PLANES[3]
	belt = float(np.median(low))
	shut = (-c - b * belt) / a
	lean = -b / a
	sample = lambda values, x: float(np.interp(x, xs[first:last + 1], values))
	panes = {}
	for part, (begin, finish, hidden_begin, hidden_finish) in (("fixed", (start, shut, INTO_PILLAR, 0.0)), ("door", (shut, end, 0.0, INTO_PILLAR))):
		marks = stations(begin, finish, hidden_begin, hidden_finish)
		grid, uvs = [], []
		for mark in marks:
			at = float(np.clip(mark, start, end))
			bottom, top = sample(low, at), sample(high, at)
			u = across(mark, begin, finish, hidden_begin, hidden_finish)
			column_points, column_uvs = [], []
			#a corner buried both ways comes out through the pillar's far side
			tucked = INTO_RAIL if begin <= mark <= finish else CORNER_TUCK
			for z in stations(bottom, top, BELOW_BELT, tucked, 3):
				#the cut leans with the shut line so the two panes meet edge to edge, the far ends stand with their pillars
				column_points.append((mark + lean * (z - belt) * max(1 - abs(mark - shut) / SHUT_REACH, 0), side * sample(plane, at), z))
				column_uvs.append(cell_uv(u, 1 - across(z, bottom, top, BELOW_BELT, INTO_RAIL), PANE_CELL))
			grid.append(column_points)
			uvs.append(column_uvs)
		grid, uvs = np.array(grid), np.array(uvs)
		normals = np.zeros_like(grid)
		normals[..., 1] = side
		panes[part] = sheet_mesh(grid, normals, uvs)
	report = dict(side=side, start=round(float(start), 1), shut=round(shut, 1), end=round(float(end), 1), belt=round(belt, 1),
		top=(round(float(high.min()), 1), round(float(high.max()), 1)), plane=(round(float(plane.min()), 2), round(float(plane.max()), 2)),
		rail=(round(float(rail.min()), 2), round(float(rail.max()), 2)), pushed=round(float(pushed.max()), 2) if len(pushed) else None)
	return panes, report


def rear_pane(triangles):
	near = depth(triangles, 0, -1, 1, (REAR_Y[0], REAR_Z[0]), (REAR_Y[1], REAR_Z[1]))
	ys = REAR_Y[0] + (np.arange(near.shape[1]) + 0.5) * PITCH
	zs = REAR_Z[0] + (np.arange(near.shape[0]) + 0.5) * PITCH
	surface = np.where(np.isfinite(near), near, -1e4)
	reach = 2 * round(REAR_REACH / PITCH) + 1
	pit = ndimage.grey_closing(surface, size=(reach, reach)) - surface > REAR_DEEP
	labels, count = ndimage.label(pit)
	window = labels == 1 + int(np.argmax(ndimage.sum(pit, labels, range(1, count + 1))))
	columns = np.nonzero(window.any(0))[0]
	lip, roof = [], []
	for column in columns:
		rows = np.nonzero(window[:, column])[0]
		#the deck lip under the opening and the roof edge over it, as x and z
		lip.append((-near[rows[0] - 1, column], zs[rows[0]] - PITCH / 2))
		roof.append((-near[rows[-1] + 1, column], zs[rows[-1]] + PITCH / 2))
	lip, roof = (np.stack([smooth(values[:, 0], 13), smooth(values[:, 1], 13)], 1) for values in (np.array(lip), np.array(roof)))
	start, end = ys[columns[0]] - PITCH / 2, ys[columns[-1]] + PITCH / 2
	grid, normals, uvs = [], [], []
	for mark in stations(start, end, REAR_SIDE, REAR_SIDE):
		at = float(np.clip(mark, ys[columns[0]], ys[columns[-1]]))
		bottom = np.array([np.interp(at, ys[columns], lip[:, i]) for i in range(2)])
		top = np.array([np.interp(at, ys[columns], roof[:, i]) for i in range(2)])
		length = float(np.linalg.norm(top - bottom))
		along = (top - bottom) / length
		inward = np.array((along[1], -along[0]))
		u = across(mark, start, end, REAR_SIDE, REAR_SIDE)
		column_points, column_normals, column_uvs = [], [], []
		for t in stations(0.0, length, REAR_BELOW, 0.0, 3):
			x, z = bottom + inward * REAR_UNDER + along * t
			column_points.append((x, mark, z))
			column_normals.append((-inward[0], 0.0, -inward[1]))
			column_uvs.append(cell_uv(u, 1 - across(t, 0.0, length, REAR_BELOW, REAR_UNDER), PANE_CELL))
		grid.append(column_points)
		normals.append(column_normals)
		uvs.append(column_uvs)
	report = dict(start=round(float(start), 1), end=round(float(end), 1), lip=[round(float(v), 1) for v in lip[len(lip) // 2]],
		roof=[round(float(v), 1) for v in roof[len(roof) // 2]])
	return sheet_mesh(np.array(grid), np.array(normals), np.array(uvs)), report


def windscreen_uv(points):
	#round the wrap by angle about a point behind the glass, up it by height between the edges found at that angle
	angle = np.arctan2(points[:, 1], points[:, 0] - 10.0)
	u = (angle - angle.min()) / (angle.max() - angle.min())
	bins = np.clip((u * 24).astype(int), 0, 23)
	low = smooth(np.array([points[bins == i, 2].min() for i in range(24)]), 3)
	high = smooth(np.array([points[bins == i, 2].max() for i in range(24)]), 3)
	centres = (np.arange(24) + 0.5) / 24
	bottom, top = np.interp(u, centres, low), np.interp(u, centres, high)
	v = np.clip((top - points[:, 2]) / np.maximum(top - bottom, 1e-3), 0, 1)
	return np.stack(cell_uv(u, v, WINDSCREEN_CELL), 1)


def noise(shape, scale, rng):
	field = ndimage.zoom(rng.random((shape[0] // scale + 2, shape[1] // scale + 2), dtype=np.float32), scale, order=3)
	return field[:shape[0], :shape[1]]


def dust_cell(width, height, rng, wiped):
	v, u = np.mgrid[0:height, 0:width].astype(np.float32)
	u, v = (u + 0.5) / width, (v + 0.5) / height
	rim = np.minimum(np.minimum(u, 1 - u), np.minimum(v, (1 - v) * 0.7))
	grain = noise((height, width), 32, rng) * 0.6 + noise((height, width), 8, rng) * 0.4
	dust = np.clip(1 - rim / (0.25 * (0.75 + 0.5 * grain)), 0, 1) ** 1.6
	#runs where water has carried the dust down
	streak = ndimage.gaussian_filter(rng.random((height, width), dtype=np.float32), (height / 5, 0.7))
	streak = np.clip((streak - streak.mean()) / streak.std(), 0, 2) / 2
	dust = np.clip(dust + 0.12 * grain + 0.1 * streak * (0.4 + v), 0, 1)
	if wiped:
		film = 0.25 + 0.15 * grain
		aspect = width / height
		for pivot in (0.3, 0.62):
			radius = np.hypot((u - pivot) * aspect, v - 1.06)
			sweep = np.degrees(np.arctan2(1.06 - v, (u - pivot) * aspect))
			arc = (np.clip((radius - 0.2) / 0.03, 0, 1) * np.clip((0.98 - radius) / 0.03, 0, 1)
				* np.clip((sweep - 22) / 4, 0, 1) * np.clip((158 - sweep) / 4, 0, 1))
			film = film * (1 - 0.85 * arc)
		dust = np.maximum(dust, film)
	return dust


def sheet():
	rng = np.random.default_rng(SEED)
	dust = np.zeros((SIZE, SIZE), np.float32)
	for (left, top, width, height), wiped in ((WINDSCREEN_CELL, True), (PANE_CELL, False)):
		dust[top:top + height, left:left + width] = dust_cell(width, height, rng, wiped)
	diffuse = np.empty((SIZE, SIZE, 4), np.float32)
	diffuse[..., :3] = TINT * (1 - 0.85 * dust[..., None]) + DUST * 0.85 * dust[..., None]
	diffuse[..., 3] = CLEAR_ALPHA + (DUST_ALPHA - CLEAR_ALPHA) * dust
	normal = np.empty((SIZE, SIZE, 4), np.float32)
	normal[..., :3] = (0.5, 0.5, 1.0)
	#dust kills the shine and the reflection
	normal[..., 3] = 1 - 0.8 * dust
	mask = 0.7 * (1 - 0.85 * dust)
	image = lambda array, mode: Image.fromarray((np.clip(array, 0, 1) * 255 + 0.5).astype(np.uint8), mode)
	image(diffuse, "RGBA").save(ATLAS / f"{SHEET}_d.png")
	image(normal, "RGBA").save(ATLAS / f"{SHEET}_n.png")
	image(mask, "L").resize((SIZE // 2, SIZE // 2), Image.Resampling.BOX).save(ATLAS / f"{SHEET}_m.png")
	for kind, format in (("d", "BC3_UNORM"), ("n", "BC3_UNORM"), ("m", "BC1_UNORM")):
		texconv(f"{SHEET}_{kind}", format, kind != "m")


def find(model, name):
	parents = {id(child): node for node in model.roots[0].tree() if isinstance(node, N.NiNode) for child in node.children if child is not None}
	shape = next((b for b in model.roots[0].tree() if isinstance(b, N.NiTriShape) and b.name == name.encode()), None)
	return shape, parents.get(id(shape))


def wear_sheet(shape):
	shader = next(p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty))
	textures = shader.texture_set.textures
	textures[0] = (PREFIX + SHEET + "_d.dds").encode()
	textures[1] = (PREFIX + SHEET + "_n.dds").encode()
	textures[5] = (PREFIX + SHEET + "_m.dds").encode()


def place(model, name, parent_name, mesh, donor, after):
	points, normals, uvs, faces = mesh
	shape, parent = find(model, name)
	target = next(b for b in model.roots[0].tree() if isinstance(b, N.NiNode) and b.name == parent_name.encode())
	if shape is None:
		shape = N.NiTriShape()
		shape.name = name.encode()
		shape.flags = donor.flags
		shape.scale = 1.0
		shape.rotation.set_identity()
		shape.data = N.NiTriShapeData()
		shape.data.consistency_flags = donor.data.consistency_flags
		copy_properties(shape, donor, model)
	elif parent is not target:
		parent.remove_child(shape)
	shape.translation.x = shape.translation.y = shape.translation.z = 0
	if shape not in list(target.children):
		children = [child for child in target.children if child is not None]
		anchor = next((i for i, child in enumerate(children) if child.name == after.encode()), len(children) - 1)
		children.insert(anchor + 1, shape)
		target.num_children = len(children)
		target.children.update_size()
		for i, child in enumerate(children):
			target.children[i] = child
	offset = np.array(HINGES[parent_name]) if parent_name in HINGES else np.zeros(3)
	fill(shape, points - offset, normals, [tuple(face) for face in faces.tolist()], uvs, tangents=True)
	wear_sheet(shape)
	return shape


def whole_windscreen(model):
	#the source model cut the windscreen's two corners off as shapes of their own
	windscreen, _ = find(model, WINDSCREEN)
	points = [np.array([p.as_list() for p in windscreen.data.vertices])]
	normals = [np.array([n.as_list() for n in windscreen.data.normals])]
	faces = [np.array(list(windscreen.data.get_triangles()))]
	count = len(points[0])
	for name, _ in DOOR_PANES.values():
		corner, parent = find(model, name)
		if corner is None or parent.name != b"Body" or corner.data.center.x < CORNER_X:
			continue
		points.append(np.array([p.as_list() for p in corner.data.vertices]))
		normals.append(np.array([n.as_list() for n in corner.data.normals]))
		faces.append(np.array(list(corner.data.get_triangles())) + count)
		count += len(points[-1])
	wear_sheet(windscreen)
	if len(points) == 1:
		return windscreen
	points = np.concatenate(points)
	fill(windscreen, points, np.concatenate(normals), [tuple(face) for face in np.concatenate(faces).tolist()],
		windscreen_uv(points), tangents=True)
	return windscreen


def main():
	model = load(MODEL)
	triangles, flags = shell(model)
	windscreen = whole_windscreen(model)
	after = WINDSCREEN
	for side in (1, -1):
		panes, report = side_panes(triangles, flags, side)
		print("side", report)
		name, door = DOOR_PANES[side]
		place(model, name, door, panes["door"], windscreen, "")
		place(model, FIXED_PANES[side], "Body", panes["fixed"], windscreen, after)
		after = FIXED_PANES[side]
	mesh, report = rear_pane(triangles)
	print("rear", report)
	place(model, REAR_PANE, "Body", mesh, windscreen, after)
	with MODEL.open("wb") as stream:
		model.write(stream)
	sheet()
	from build_vehicle_door_props import build
	from build_prop_dust import process
	build(("highwayman",))
	process(MESHES, False)


if __name__ == "__main__":
	main()
