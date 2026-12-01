#!/usr/bin/env python3
"""Give the Highwayman sealed-beam headlamps and modelled tail lamps.

The source paints its four headlamp domes one flat colour on islands a few
pixels wide, so each dome is projected flat onto the lamp face and the whole
Front_lifgt cell of atlas 3 carries one lens: a silvered reflector behind
concentric rings, vertical flutes across the lower half and grime towards the
rim. The tail lamps were flat unlit ovals. They become a raised chrome rim
round a domed lens, red and ribbed for the brake lamp, clear for the reverse,
lit like the body and reflecting like its chrome. The headlamp and tail lamp
glows and smashed faces are copies of the lens glass lifted just proud of it,
and each headlight anchor moves onto its pair of lamps so the beam starts at
the glass."""

import io
import math
import os
import subprocess
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED="0"))

import numpy as np
from PIL import Image
from pyffi.formats.nif import NifFormat as N
from scipy import ndimage

from highwayman_data import ATLAS_PADDING, atlas_box
from make_highwayman_textures import environment_mask, hulk_image, padded_tile
from reduce_environment_masks import reduce_masks
from reduce_highwayman_normals import reduce_normals


ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / "mod/meshes/drivables/highwayman"
ATLAS = ROOT / "assets/work/highwayman/textures_png"
DDS = ROOT / "mod/textures/drivables"
TEXCONV = Path("/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe")
LENS = "Front_lifgt"
HEADLAMP_SHAPE = b"HighwaymanBody3"
HEADLAMP_MODELS = ("highwayman_onebody.nif", "highwayman_hulk.nif")
ART = 1024
SEED = 3
DIRT = np.array([.42, .37, .30])
GLASS_GLOSS = .9
GLASS_MASK = .5
#the tail lamp sheet: chrome on the left half, brake lens top right, reverse lens bottom right
LAMP_SHEET = 1024
CHROME_GREY = .1
CHROME_GLOSS = .94
CHROME_MASK = .8
LENS_MASK = .35
PREFIX = b"textures\\drivables\\"
LAMP_TEXTURES = [PREFIX + b"highwayman_lamp_d.dds", PREFIX + b"highwayman_lamp_n.dds", b"", b"",
	b"textures\\effects\\shinydull_e.dds", PREFIX + b"highwayman_lamp_m.dds"]
#fin end facing, from merge_highwayman_onebody's lamp placement
FACE = np.array([-0.921982, 0, -0.387233])
UP = np.array([-0.387233, 0, 0.921982])
SIDE = np.array([0.0, 1.0, 0.0])
BRAKE = ((-239.6, 64.5, 72.0), (-239.6, -64.5, 72.0))
REVERSE = ((-235.0, 64.5, 61.0), (-235.0, -64.5, 61.0))
#(radius fraction, height along the face) from the rim inwards; the glow sits at .72 and the smashed face at .84
BRAKE_BEZEL = (4.2, 8.9, ((1.0, -.3), (1.0, .35), (.96, .7), (.88, .85), (.8, .65), (.76, .4)))
BRAKE_LENS = (3.2, 7.6, ((1.0, .4), (.8, .52), (.5, .59), (0.0, .62)))
REVERSE_BEZEL = (3.9, 4.3, ((1.0, -.3), (1.0, .3), (.94, .6), (.84, .7), (.77, .45)))
REVERSE_LENS = (3.0, 3.35, ((1.0, .4), (.6, .53), (0.0, .6)))
SEGMENTS = 48


def noise(rng, size, sigma, octaves=4):
	total, amplitude, weight = np.zeros((size, size), np.float32), 1.0, 0.0
	for octave in range(octaves):
		layer = ndimage.gaussian_filter(rng.standard_normal((size, size)).astype(np.float32), sigma / 2 ** octave, mode="wrap")
		total += layer / layer.std() * amplitude
		weight += amplitude
		amplitude *= .5
	return total / weight


def normal_from(height, strength):
	gy, gx = np.gradient(ndimage.gaussian_filter(height, 1.5) * strength)
	#rows run down the image, so green is flipped to match the atlas convention
	normal = np.stack([-gx, gy, np.ones_like(gx)], -1)
	return normal / np.linalg.norm(normal, axis=-1, keepdims=True)


def art():
	size = ART
	yy, xx = np.mgrid[0:size, 0:size].astype(np.float32)
	u, v = (xx + .5) / size * 2 - 1, (yy + .5) / size * 2 - 1
	r = np.hypot(u, v)
	rng = np.random.default_rng(SEED)
	grime = np.clip(noise(rng, size, 60) * .5 + .25 + np.clip(r - .6, 0, 1) * 1.2, 0, 1)
	silver = .35 + .55 * np.clip(1 - r, 0, 1) ** .6 + .25 * np.exp(-(r / .12) ** 2)
	shield = np.exp(-(u / .13) ** 2 - ((v + .02) / .09) ** 2) * .6
	rings = .5 + .5 * np.cos(r * np.pi * 9)
	flutes = .5 + .5 * np.cos(u * np.pi * 26)
	band = (v > .05) & (r < .86)
	prism = np.where(band, flutes, rings)
	lum = np.clip((silver - shield * .5) * (.82 + .18 * prism) + np.exp(-(r / .04) ** 2) * .3, 0, 1.2)
	colour = np.stack([lum * .93, lum * .96, lum], -1)
	colour = colour * (1 - .45 * grime[..., None]) + DIRT * .45 * grime[..., None]
	rim = np.clip((r - .92) / .06, 0, 1)[..., None]
	headlamp = colour * (1 - rim) + .08 * rim
	headlamp_normal = normal_from(prism * .5 + .3 * (1 - r), 6)
	ribs = .5 + .5 * np.cos(v * np.pi * 22)
	core = np.exp(-((u / .55) ** 2 + (v / .8) ** 2))
	red = np.stack([.55 + .35 * core, .03 + .03 * core, .02 + .02 * core], -1) * (.75 + .25 * ribs[..., None])
	red = red * (1 - .35 * grime[..., None]) + DIRT * .2 * grime[..., None]
	clear = np.array([.78, .76, .70]) * (.7 + .3 * ribs[..., None]) * (.75 + .25 * core[..., None])
	clear = clear * (1 - .4 * grime[..., None]) + DIRT * .3 * grime[..., None]
	return headlamp, headlamp_normal, red, clear, normal_from(ribs, 5)


def to_image(array, mode):
	return Image.fromarray((np.clip(array, 0, 1) * 255 + .5).astype(np.uint8), mode)


def paint_headlamp_cell(headlamp, normal):
	_, left, top, width, _ = atlas_box(LENS)
	cell = (width, width)
	diffuse = Image.open(ATLAS / "highwayman_3_d.png").convert("RGBA")
	normals = Image.open(ATLAS / "highwayman_3_n.png").convert("RGBA")
	mask = Image.open(ATLAS / "highwayman_3_m.png").convert("L")
	lens = to_image(np.concatenate([headlamp, np.ones(headlamp.shape[:2] + (1,))], -1), "RGBA")
	bump = to_image(np.concatenate([normal * .5 + .5, np.full(normal.shape[:2] + (1,), GLASS_GLOSS)], -1), "RGBA")
	diffuse.paste(padded_tile(lens, cell), (left, top))
	normals.paste(padded_tile(bump, cell), (left, top))
	mask.paste(padded_tile(Image.new("L", lens.size, round(GLASS_MASK * 255)), cell), (left, top))
	diffuse.save(ATLAS / "highwayman_3_d.png", optimize=True)
	normals.save(ATLAS / "highwayman_3_n.png", optimize=True)
	mask.save(ATLAS / "highwayman_3_m.png", optimize=True)
	hulk_image(diffuse).save(ATLAS / "highwayman_3_hulk_d.png", optimize=True)


def paint_lamp_sheet(red, clear, lens_normal):
	half = LAMP_SHEET // 2
	grey = (CHROME_GREY ** (1 / 2.2))
	diffuse = np.full((LAMP_SHEET, LAMP_SHEET, 3), grey, np.float32)
	normal = np.zeros((LAMP_SHEET, LAMP_SHEET, 4), np.float32)
	normal[..., :3] = (0, 0, 1)
	normal[..., 3] = CHROME_GLOSS
	mask = np.full((LAMP_SHEET, LAMP_SHEET), CHROME_MASK, np.float32)
	for art_image, (x, y) in ((red, (half, 0)), (clear, (half, half))):
		small = np.asarray(Image.fromarray((np.clip(art_image, 0, 1) * 255).astype(np.uint8)).resize((half, half), Image.Resampling.LANCZOS)) / 255
		diffuse[y:y + half, x:x + half] = small
		bump = np.asarray(Image.fromarray(((lens_normal * .5 + .5) * 255).astype(np.uint8)).resize((half, half), Image.Resampling.LANCZOS)) / 255
		normal[y:y + half, x:x + half, :3] = bump * 2 - 1
		normal[y:y + half, x:x + half, 3] = GLASS_GLOSS
		mask[y:y + half, x:x + half] = LENS_MASK
	opaque = np.concatenate([diffuse, np.ones(diffuse.shape[:2] + (1,), np.float32)], -1)
	to_image(opaque, "RGBA").save(ATLAS / "highwayman_lamp_d.png")
	to_image(np.concatenate([normal[..., :3] * .5 + .5, normal[..., 3:]], -1), "RGBA").save(ATLAS / "highwayman_lamp_n.png")
	to_image(mask, "L").save(ATLAS / "highwayman_lamp_m.png")


def texconv(name, format, alpha):
	command = [str(TEXCONV), "-nologo", "-y", "-dx9", "-m", "0", "-f", format]
	if alpha:
		command.append("-sepalpha")
	windows = lambda path: subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()
	subprocess.run(command + ["-o", windows(DDS), windows(ATLAS / f"{name}.png")], check=True,
		stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)


def load(path):
	data = N.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def lens_uv(u, v_up):
	#a 0..1 point on the lamp face to the nif uv of the lens cell, v down
	_, left, top, width, _ = atlas_box(LENS)
	inner = width - ATLAS_PADDING * 2
	size = 4096
	return (left + ATLAS_PADDING + u * inner) / size, (top + ATLAS_PADDING + (1 - v_up) * inner) / size


def project_headlamps(path):
	model = load(path)
	shape = next(b for b in model.blocks if isinstance(b, N.NiTriShape) and b.name == HEADLAMP_SHAPE)
	data = shape.data
	_, left, top, width, _ = atlas_box(LENS)
	low_u, high_u, low_v, high_v = left / 4096, (left + width) / 4096, top / 4096, (top + width) / 4096
	uv = np.array([[t.u, t.v] for t in data.uv_sets[0]])
	matrix = np.array(shape.get_transform(model.roots[0]).as_list())
	points = np.array([v.as_list() for v in data.vertices]) @ matrix[:3, :3] + matrix[3, :3]
	triangles = np.array(list(data.get_triangles()))
	centre = uv[triangles].mean(1)
	lens = (centre[:, 0] >= low_u) & (centre[:, 0] < high_u) & (centre[:, 1] >= low_v) & (centre[:, 1] < high_v)
	vertices = np.unique(triangles[lens])
	shared = np.intersect1d(vertices, np.unique(triangles[~lens]))
	assert not len(shared), f"{path.name}: {len(shared)} lens vertices shared with other paint"
	lamps = []
	for side in (1, -1):
		ys = np.sort(points[vertices, 1][points[vertices, 1] * side > 0])
		split = ys[np.argmax(np.diff(ys))] + np.max(np.diff(ys)) / 2
		for chosen in (ys[ys * side < split * side], ys[ys * side >= split * side]):
			lamps.append(float(chosen.mean()))
	assert len(lamps) == 4, lamps
	owner = np.argmin(np.abs(points[vertices, 1][:, None] - np.array(lamps)[None, :]), axis=1)
	for index, lamp_index in zip(vertices, owner):
		y, z = points[index, 1], points[index, 2]
		lamp = lamps[lamp_index]
		own = points[vertices[owner == lamp_index]]
		cz = (own[:, 2].min() + own[:, 2].max()) / 2
		radius = (own[:, 2].max() - own[:, 2].min()) / 2
		u = .5 + (y - lamp) / radius * .5 * (1 if lamp > 0 else -1)
		v = .5 + (z - cz) / radius * .5
		data.uv_sets[0][index].u, data.uv_sets[0][index].v = lens_uv(float(np.clip(u, 0, 1)), float(np.clip(v, 0, 1)))
	#refresh tangents for the lens only, the rest of the body keeps its exported frames
	kept = {name: np.array([t.as_list() for t in getattr(data, name)]) for name in ("tangents", "bitangents")}
	shape.update_tangent_space()
	lens_vertices = set(vertices.tolist())
	for name, old in kept.items():
		array = getattr(data, name)
		for i in range(len(array)):
			if i not in lens_vertices:
				array[i].x, array[i].y, array[i].z = old[i]
	with path.open("wb") as stream:
		model.write(stream)
	return len(vertices), lamps


def lathe(centres, ry, rz, profile, region):
	#rings of SEGMENTS round each lamp centre, outer ring first, closed with a centre fan when the profile reaches 0
	vertices, uvs, triangles = [], [], []
	x0, y0, size = region
	for centre in centres:
		centre = np.array(centre)
		base = len(vertices)
		rings = 0
		for t, height in profile:
			if t == 0:
				vertices.append(centre + FACE * height)
				uvs.append((x0 + .5 * size, y0 + .5 * size))
				continue
			for i in range(SEGMENTS):
				a = 2 * math.pi * i / SEGMENTS
				vertices.append(centre + SIDE * (math.cos(a) * ry * t) + UP * (math.sin(a) * rz * t) + FACE * height)
				uvs.append((x0 + (.5 + .5 * t * math.cos(a)) * size, y0 + (.5 - .5 * t * math.sin(a)) * size))
			rings += 1
		for k in range(rings - 1):
			for i in range(SEGMENTS):
				j = (i + 1) % SEGMENTS
				a, b = base + k * SEGMENTS + i, base + k * SEGMENTS + j
				c, d = base + (k + 1) * SEGMENTS + j, base + (k + 1) * SEGMENTS + i
				triangles += [(a, c, b), (a, d, c)]
		if profile[-1][0] == 0:
			tip = len(vertices) - 1
			last = base + (rings - 1) * SEGMENTS
			for i in range(SEGMENTS):
				triangles.append((last + i, tip, last + (i + 1) % SEGMENTS))
	return np.array(vertices), np.array(uvs), triangles


def lamp_shape(name, parts, template):
	vertices, uvs, triangles = [], [], []
	for centres, (ry, rz, profile), region in parts:
		v, uv, t = lathe(centres, ry, rz, profile, region)
		triangles += [tuple(i + len(vertices) for i in tri) for tri in t]
		vertices += list(v)
		uvs += list(uv)
	vertices = np.array(vertices)
	normals = np.zeros_like(vertices)
	for a, b, c in triangles:
		face = np.cross(vertices[b] - vertices[a], vertices[c] - vertices[a])
		normals[[a, b, c]] += face
	normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9)
	#the fan winds towards the face, flip any normal that ended up pointing into the fin
	flip = normals @ FACE < 0
	if flip.mean() > .5:
		triangles = [(a, c, b) for a, b, c in triangles]
		normals = -normals
	data = N.NiTriShapeData()
	data.num_vertices = len(vertices)
	data.has_vertices = data.has_normals = True
	data.num_uv_sets = 1
	data.extra_vectors_flags = 16
	for array in (data.vertices, data.normals, data.uv_sets, data.tangents, data.bitangents):
		array.update_size()
	for i, (p, n, (u, v)) in enumerate(zip(vertices, normals, uvs)):
		data.vertices[i].x, data.vertices[i].y, data.vertices[i].z = p
		data.normals[i].x, data.normals[i].y, data.normals[i].z = n
		data.uv_sets[0][i].u, data.uv_sets[0][i].v = u, v
	data.set_triangles(triangles)
	data.consistency_flags = template.data.consistency_flags
	data.update_center_radius()
	shape = N.NiTriShape()
	shape.name = name
	shape.flags = template.flags
	shape.rotation.set_identity()
	shape.scale = 1.0
	shape.data = data
	material = N.NiMaterialProperty()
	material.name = name
	for colour in (material.ambient_color, material.diffuse_color):
		colour.r = colour.g = colour.b = 1
	material.alpha = 1
	material.glossiness = 80
	lighting = N.BSShaderPPLightingProperty()
	lighting.shader_type = N.BSShaderType.SHADERDEFAULT
	lighting.shader_flags.sf_specular = True
	lighting.shader_flags.sf_environment_mapping = True
	lighting.shader_flags.sf_z_buffer_test = True
	lighting.shader_flags_2.sf_2_z_buffer_write = True
	lighting.environment_map_scale = .8
	lighting.texture_set = N.BSShaderTextureSet()
	lighting.texture_set.num_textures = 6
	lighting.texture_set.textures.update_size()
	for i, path in enumerate(LAMP_TEXTURES):
		lighting.texture_set.textures[i] = path
	shape.add_property(material)
	shape.add_property(lighting)
	shape.update_tangent_space()
	return shape


def model_tail_lamps(path):
	model = load(path)
	fixtures = next(b for b in model.blocks if isinstance(b, N.NiNode) and b.name == b"RearLampFixtures")
	old = {child.name: child for child in fixtures.children if child is not None}
	assert set(old) == {b"RearLampHousing", b"RearLampBrakeLens", b"RearLampReverseLens"}, sorted(old)
	template = old[b"RearLampHousing"]
	chrome = (.02, .52, .44)
	shapes = [
		lamp_shape(b"RearLampHousing", [(BRAKE, BRAKE_BEZEL, chrome), (REVERSE, REVERSE_BEZEL, chrome)], template),
		lamp_shape(b"RearLampBrakeLens", [(BRAKE, BRAKE_LENS, (.5, 0.0, .5))], template),
		lamp_shape(b"RearLampReverseLens", [(REVERSE, REVERSE_LENS, (.5, .5, .5))], template),
	]
	for child in list(fixtures.children):
		fixtures.remove_child(child)
	for shape in shapes:
		fixtures.add_child(shape)
	with path.open("wb") as stream:
		model.write(stream)
	return [(s.name.decode(), s.data.num_triangles) for s in shapes]


#light shapes sit this far proud of the glass along its normals
GLOW_LIFT = .15
DEAD_LIFT = .25
REAR_GLOW_LIFT = .08
REAR_DEAD_LIFT = .14
#the beam mesh starts this far ahead of its anchor
CONE_START = 5.0
CONE_CLEAR = .5


def root_matrix(block, root):
	return np.array(block.get_transform(root).as_list(), dtype=float)


def into(block, root, points, normals):
	matrix = root_matrix(block, root)
	inverse = np.linalg.inv(matrix[:3, :3])
	return (points - matrix[3, :3]) @ inverse, normals @ inverse


def welded(points, normals, triangles):
	#lens faces as their own vertex set, one entry per used vertex
	used = np.unique(triangles)
	remap = {old: new for new, old in enumerate(used)}
	return points[used], normals[used], [tuple(remap[i] for i in t) for t in triangles]


def fill(shape, points, normals, triangles, uvs, alphas=None, tangents=False):
	data = N.NiTriShapeData()
	data.num_vertices = len(points)
	data.has_vertices = data.has_normals = True
	data.num_uv_sets = 1
	data.has_vertex_colors = alphas is not None
	data.extra_vectors_flags = 16 if tangents else 0
	for array in (data.vertices, data.normals, data.uv_sets, data.vertex_colors, data.tangents, data.bitangents):
		array.update_size()
	for i, (p, n, (u, v)) in enumerate(zip(points, normals, uvs)):
		data.vertices[i].x, data.vertices[i].y, data.vertices[i].z = p
		length = max(float(np.linalg.norm(n)), 1e-9)
		data.normals[i].x, data.normals[i].y, data.normals[i].z = n / length
		data.uv_sets[0][i].u, data.uv_sets[0][i].v = u, v
		if alphas is not None:
			colour = data.vertex_colors[i]
			colour.r = colour.g = colour.b = 1
			colour.a = float(alphas[i])
	data.set_triangles(triangles)
	data.consistency_flags = shape.data.consistency_flags
	data.update_center_radius()
	shape.data = data
	if tangents:
		shape.update_tangent_space()


def fade(radius):
	#the glow disc's falloff: full over the inner half, clear at the rim
	return np.clip((1 - radius) / .45, 0, 1)


def headlamp_lenses(model):
	root = model.roots[0]
	body3 = next(b for b in model.blocks if isinstance(b, N.NiTriShape) and b.name == HEADLAMP_SHAPE)
	_, left, top, width, _ = atlas_box(LENS)
	low_u, high_u, low_v, high_v = left / 4096, (left + width) / 4096, top / 4096, (top + width) / 4096
	matrix = root_matrix(body3, root)
	data = body3.data
	points = np.array([v.as_list() for v in data.vertices]) @ matrix[:3, :3] + matrix[3, :3]
	normals = np.array([v.as_list() for v in data.normals]) @ matrix[:3, :3]
	uv = np.array([[t.u, t.v] for t in data.uv_sets[0]])
	triangles = np.array(list(data.get_triangles()))
	centre = uv[triangles].mean(1)
	lens = triangles[(centre[:, 0] >= low_u) & (centre[:, 0] < high_u) & (centre[:, 1] >= low_v) & (centre[:, 1] < high_v)]
	return points, normals, lens


def fit_headlamps(model):
	root = model.roots[0]
	points, normals, lens = headlamp_lenses(model)
	report = []
	for side, sign in (("L", 1), ("R", -1)):
		mine = lens[points[lens].mean(1)[:, 1] * sign > 0]
		vertices = np.unique(mine)
		ys = np.sort(points[vertices, 1])
		cut = ys[np.argmax(np.diff(ys))] + np.max(np.diff(ys)) / 2
		lamps = []
		for chosen in (vertices[points[vertices, 1] < cut], vertices[points[vertices, 1] >= cut]):
			lamp = points[chosen]
			lamps.append((lamp[:, 1].mean(), (lamp[:, 2].min() + lamp[:, 2].max()) / 2, (lamp[:, 2].max() - lamp[:, 2].min()) / 2))
		front = points[vertices, 0].max()
		anchor = next(b for b in model.blocks if isinstance(b, N.NiNode) and b.name == f"Headlight{side}".encode())
		anchor.translation.x = front + CONE_CLEAR - CONE_START
		anchor.translation.y = float(np.mean([l[0] for l in lamps]))
		anchor.translation.z = float(np.mean([l[1] for l in lamps]))
		lens_points, lens_normals, faces = welded(points, normals, mine)
		lens_normals = lens_normals / np.linalg.norm(lens_normals, axis=1, keepdims=True)
		owner = [min(range(2), key=lambda k: abs(lamps[k][0] - p[1])) for p in lens_points]
		plane = np.array([((p[1] - lamps[k][0]) / lamps[k][2], (p[2] - lamps[k][1]) / lamps[k][2]) for p, k in zip(lens_points, owner)])
		radius = np.clip(np.hypot(plane[:, 0], plane[:, 1]), 0, 1)
		uvs = [(.5 + .5 * u * sign, .5 - .5 * v) for u, v in plane]
		for name, lift, alphas, tangents in ((f"HeadlampGlow{side}", GLOW_LIFT, fade(radius), False),
				(f"HeadlampDead{side}", DEAD_LIFT, None, False)):
			shape = next(b for b in model.blocks if isinstance(b, N.NiTriShape) and b.name == name.encode())
			local, local_normals = into(shape, root, lens_points + lens_normals * lift, lens_normals)
			fill(shape, local, local_normals, faces, uvs, alphas, tangents)
		report.append((side, round(float(front), 2), [tuple(round(float(x), 1) for x in l) for l in lamps]))
	return report


def fit_tail_lamps(model):
	root = model.roots[0]
	report = []
	for lens_name, glow_prefix, dead_suffix, centres, (ry, rz, _) in (
			(b"RearLampBrakeLens", "RearLampBrakeGlow", "Brake", BRAKE, BRAKE_LENS),
			(b"RearLampReverseLens", "RearLampReverseGlow", "Reverse", REVERSE, REVERSE_LENS)):
		lens = next(b for b in model.blocks if isinstance(b, N.NiTriShape) and b.name == lens_name)
		matrix = root_matrix(lens, root)
		points = np.array([v.as_list() for v in lens.data.vertices]) @ matrix[:3, :3] + matrix[3, :3]
		normals = np.array([v.as_list() for v in lens.data.normals]) @ matrix[:3, :3]
		triangles = np.array(list(lens.data.get_triangles()))
		for index, (side, centre) in enumerate(zip("LR", centres)):
			mine = triangles[points[triangles].mean(1)[:, 1] * (1 if side == "L" else -1) > 0]
			lens_points, lens_normals, faces = welded(points, normals, mine)
			lens_normals = lens_normals / np.linalg.norm(lens_normals, axis=1, keepdims=True)
			offset = lens_points - np.array(centre)
			plane = np.stack([offset @ SIDE / ry, offset @ UP / rz], -1)
			radius = np.clip(np.hypot(plane[:, 0], plane[:, 1]), 0, 1)
			uvs = [(.5 + .5 * u, .5 - .5 * v) for u, v in plane]
			for name, lift, alphas, tangents in ((f"{glow_prefix}{side}", REAR_GLOW_LIFT, fade(radius), False),
					(f"RearLampDead{index}{dead_suffix}", REAR_DEAD_LIFT, np.ones(len(lens_points)), True)):
				shape = next(b for b in model.blocks if isinstance(b, N.NiTriShape) and b.name == name.encode())
				local, local_normals = into(shape, root, lens_points + lens_normals * lift, lens_normals)
				fill(shape, local, local_normals, faces, [(.05 + .9 * u, .05 + .9 * v) for u, v in uvs]
					if name.startswith("RearLampDead") else uvs, alphas, tangents)
			report.append((lens_name.decode(), side, len(faces)))
	return report


def fit_lights(path):
	model = load(path)
	report = fit_headlamps(model), fit_tail_lamps(model)
	with path.open("wb") as stream:
		model.write(stream)
	return report


def main():
	headlamp, headlamp_normal, red, clear, lens_normal = art()
	paint_headlamp_cell(headlamp, headlamp_normal)
	paint_lamp_sheet(red, clear, lens_normal)
	for name, format, alpha in (("highwayman_3_d", "BC1_UNORM", True), ("highwayman_3_hulk_d", "BC1_UNORM", True),
			("highwayman_3_n", "BC3_UNORM", True), ("highwayman_3_m", "BC1_UNORM", False),
			("highwayman_lamp_d", "BC1_UNORM", True), ("highwayman_lamp_n", "BC3_UNORM", True),
			("highwayman_lamp_m", "BC1_UNORM", False)):
		texconv(name, format, alpha)
	reduce_masks(ROOT/'mod/textures/drivables', ROOT/'mod/textures/drivables', ('highwayman_3_m.dds',))
	reduce_normals(DDS, DDS, ('highwayman_3_n.dds',))
	for name in HEADLAMP_MODELS:
		print(name, "headlamp lens vertices and lamp centres", project_headlamps(MESHES / name))
	print("tail lamps", model_tail_lamps(MESHES / "highwayman_onebody.nif"))
	print("light shapes", fit_lights(MESHES / "highwayman_onebody.nif"))


if __name__ == "__main__":
	main()
