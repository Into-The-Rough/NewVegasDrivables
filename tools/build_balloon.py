"""Rig the Viva hot air balloon as balloon_onebody.nif and its wreck.

usage: python3 tools/build_balloon.py [--report mod/meshes/drivables/balloon/build_report.json]
needs: tools/make_balloon_textures.py and tools/compile_texture_manifest.sh assets/work/balloon/textures_png

the source OBJ is y up with the pilot's instruments on its -x side. it goes into the
hoverbike onebody rig (BSFadeNode > Bip01 > Base > RotControl > Body) turned to +x forward,
the basket floor on the origin. the envelope is re-mapped for the surplus canvas sheet:
u once round from a gore seam, v from the mouth to the crown. the burner gets a
##BurnerFlame and a ##PilotFlame (crossed additive cards the plugin scales) and the crown's
deflation panel sits under ##CrownVent so the vent line can lift it. a ##Streamer chain hangs
off a load cable for the plugin to fly in the air the basket meets.
"""
import argparse
import hashlib
import io
import json
import math
import time
from pathlib import Path

if not hasattr(time, "clock"):
	time.clock = time.perf_counter

import numpy as np
from pyffi.formats.nif import NifFormat as N
from scipy.interpolate import PchipInterpolator
from scipy.spatial import ConvexHull

from build_vertibird_onebody import load, find, make_node
from build_phys_proxy import convex_shape

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "assets/work/balloon/source/viva_balloon.obj"
RIG = ROOT / "mod/meshes/drivables/hoverbike/hoverbike_onebody.nif"
OUT = ROOT / "mod/meshes/drivables/balloon"
KHK = 7.0
#2300 units per obj unit hangs the burner 2.1 m over the basket floor
SCALE = 2300.0
GORES = 14
MASS = 450.0
#the pilot stands aft and to port of the instrument panel, the companion to starboard
PILOT = (-12.0, 22.0)
TEX = "textures\\drivables\\"

#material -> (shape group, texture, finish); finishes: canvas, matte, metal, glass
PARTS = {
	"material_1": ("envelope", "balloon_envelope", "canvas"),
	"balenv": ("vent", "balloon_vent", "canvas"),
	"RED": ("vent", "balloon_vent", "canvas"),
	"load": ("crown", "balloon_rope", "matte"),
	"loadringtop": ("crown", "balloon_steel", "metal"),
	"Preview": ("crown", "balloon_steel", "metal"),
	"material_2": ("mouth", "balloon_mouth", "canvas"),
	"material_17": None,
	"material_3": ("floor", "balloon_floor", "matte"),
	"material_4": ("wicker", "balloon_wicker", "canvas"),
	"material_5": ("leather", "balloon_leather", "matte"),
	"material_6": ("leather", "balloon_leather", "matte"),
	"material_7": ("rail", "balloon_rail", "matte"),
	"material_8": ("tanks", "balloon_tank", "metal"),
	"material_9": ("panel", "balloon_panel", "matte"),
	"material_10": ("altimeter", "balloon_altimeter", "glass"),
	"material_11": ("variometer", "balloon_variometer", "glass"),
	"material_12": ("heatgauge", "balloon_heatgauge", "glass"),
	"material_13": ("pouch", "balloon_leather", "matte"),
	"material_14": ("plate", "balloon_plate", "matte"),
	"material_15": ("frame", "balloon_steel", "metal"),
	"material_16": ("poles", "balloon_leather", "matte"),
	"material_36": ("cables", "balloon_cable", "metal"),
	"material_40": ("cables", "balloon_cable", "metal"),
	"material_41": ("cables", "balloon_cable", "metal"),
	"material_42": ("cables", "balloon_cable", "metal"),
	"material_37": ("burner", "balloon_steel", "metal"),
	"material_38": ("burner", "balloon_steel", "metal"),
	"material_39": ("burner", "balloon_steel", "metal"),
	"material_43": ("valves", "balloon_brass", "metal"),
	"material_44": ("valves", "balloon_brass", "metal"),
	"material_45": ("valves", "balloon_brass", "metal"),
	"material_46": ("valves", "balloon_brass", "metal"),
	"RedBurnerSteel": ("burner", "balloon_burner", "metal"),
	"tanccover": ("tankcover", "balloon_tankcover", "canvas"),
	"brass": ("valves", "balloon_brass", "metal"),
	"silver": ("valves", "balloon_steel", "metal"),
}
#fabric is seen from inside the basket and through the mouth, so it draws both faces
DOUBLE_SIDED = {"envelope", "vent", "mouth", "wicker", "tankcover"}
ENVELOPE_GROUPS = ("envelope", "mouth", "crown")
#the source envelope and skirt are coarse, both are refitted as smooth gores at this density
ENVELOPE_GRID = (72, 12)
SKIRT_GRID = (8, 8)
#source mouth material below this height is the burner's coils
SKIRT_FLOOR = 300.0
#the wreck is the basket alone: its envelope, burner and everything that held them are gone
WRECK_DROPPED = ("BalloonEnvelope", "##BurnerFlame", "##PilotFlame", "##Streamer", "BalloonBurner", "BalloonBurnerSteel",
	"BalloonFrameSteel", "BalloonPolesLeather", "BalloonCablesCable")
#the brass runs from the tanks up to the burner, the wreck keeps only the fittings inside the basket
WRECK_TRIMMED = ("BalloonValvesBrass",)
#faction liveries repaint only the fabric, every other block stays the surplus balloon's
LIVERIES = ("ncr", "legion", "brotherhood")
LIVERY_TEXTURES = ("balloon_envelope", "balloon_vent")
#the streamer hangs off the front starboard load cable this share of the way up, the plugin flies it
STREAMER_TIE = 0.45
STREAMER_SEGMENTS = 6
STREAMER_LENGTH = 14.0
STREAMER_WIDTH = (6.0, 3.8)


def parse(path):
	pos, nrm, uv = [], [], []
	groups = {}
	material = None
	for line in open(path, errors="replace"):
		if line.startswith("v "):
			pos.append([float(x) for x in line.split()[1:4]])
		elif line.startswith("vn "):
			nrm.append([float(x) for x in line.split()[1:4]])
		elif line.startswith("vt "):
			uv.append([float(x) for x in line.split()[1:3]])
		elif line.startswith("usemtl"):
			material = line.split()[1]
		elif line.startswith("f "):
			corners = []
			for token in line.split()[1:]:
				p = token.split("/")
				corners.append((int(p[0]) - 1, int(p[1]) - 1 if len(p) > 1 and p[1] else -1,
					int(p[2]) - 1 if len(p) > 2 and p[2] else -1))
			faces = groups.setdefault(material, [])
			for i in range(1, len(corners) - 1):
				faces.append((corners[0], corners[i], corners[i + 1]))
	return np.array(pos), np.array(nrm), np.array(uv), groups


class Frame:
	"""obj (x, y up, z) -> game (x forward, y left, z up) with the basket floor on the origin"""

	def __init__(self, pos, groups):
		basket = np.array([pos[c[0]] for f in groups["material_4"] for c in f])
		floor = np.array([pos[c[0]] for f in groups["material_3"] for c in f])
		self.origin = np.array([(basket[:, 0].min() + basket[:, 0].max()) / 2, floor[:, 1].min(),
			(basket[:, 2].min() + basket[:, 2].max()) / 2])
		self.basis = np.array([[-1.0, 0, 0], [0, 0, 1.0], [0, 1.0, 0]])

	def point(self, p):
		return (np.asarray(p) - self.origin) @ self.basis.T * SCALE

	def normal(self, n):
		n = np.asarray(n) @ self.basis.T
		return n / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-9)


def gore_seam(points, axis):
	z = points[:, 2]
	band = np.abs(z - (z.min() + 0.6 * (z.max() - z.min()))) < 0.02 * (z.max() - z.min())
	rel = points[band, :2] - axis
	angle = np.arctan2(rel[:, 1], rel[:, 0])
	radius = np.hypot(rel[:, 0], rel[:, 1])
	order = np.argsort(angle)
	grid = np.linspace(-math.pi, math.pi, 1440, endpoint=False)
	sampled = np.interp(grid, angle[order], radius[order], period=2 * math.pi)
	spectrum = np.fft.rfft(sampled - sampled.mean())
	phase = np.angle(spectrum[GORES])
	#bulge centres sit at -phase/GORES, seams half a gore away
	return (-phase / GORES) + math.pi / GORES


def fit_gores(points, axis, seam, bands):
	"""seam radius and gore bulge along the height, each band fitted as r = seam + bulge sin(pi s)"""
	rel = points[:, :2] - axis
	r = np.hypot(rel[:, 0], rel[:, 1])
	s = ((np.arctan2(rel[:, 1], rel[:, 0]) - seam) / (2 * math.pi) * GORES) % 1.0
	z = points[:, 2]
	z0, z1 = z.min(), z.max()
	t = (z - z0) / (z1 - z0)
	samples = []
	edges = np.linspace(0, 1, bands + 1)
	windows = [(0, 0.004)] + list(zip(edges[:-1], edges[1:])) + [(0.996, 1)]
	for a, b in windows:
		sel = (t >= a) & (t <= b)
		if sel.sum() < 6:
			continue
		basis = np.stack([np.ones(sel.sum()), np.sin(math.pi * s[sel])], axis=1)
		(base, bulge), *_ = np.linalg.lstsq(basis, r[sel], rcond=None)
		at = 0.0 if a == 0 and b < 0.01 else 1.0 if a > 0.99 else float(t[sel].mean())
		samples.append((at, base, max(0.0, bulge)))
	samples.sort()
	ts = np.array([x[0] for x in samples])
	keep = np.concatenate([[True], np.diff(ts) > 1e-4])
	ts = ts[keep]
	return (PchipInterpolator(ts, np.array([x[1] for x in samples])[keep]),
		PchipInterpolator(ts, np.array([x[2] for x in samples])[keep]), z0, z1)


def gore_surface(fit, axis, seam, grid, tile=None):
	"""a smooth gored surface of revolution, each gore its own grid so the load tapes crease"""
	base, bulge, z0, z1 = fit
	rows, cols = grid
	#rows sit at even steps along the profile, so the near flat crown gets its share
	fine = np.linspace(0, 1, 2001)
	length = np.concatenate([[0], np.cumsum(np.hypot(np.diff(base(fine) + bulge(fine) * 0.64), np.diff(fine) * (z1 - z0)))])
	t = np.interp(np.linspace(0, length[-1], rows + 1), length, fine)
	s = np.linspace(0, 1, cols + 1)
	radius = base(t)[:, None] + bulge(t)[:, None] * np.sin(math.pi * s)[None, :]
	verts, norms, uvs, tris = [], [], [], []
	first = 0
	for g in range(GORES):
		phi = seam + (g + s)[None, :] * 2 * math.pi / GORES
		p = np.stack(np.broadcast_arrays(axis[0] + radius * np.cos(phi), axis[1] + radius * np.sin(phi),
			(z0 + t * (z1 - z0))[:, None]), axis=-1)
		dt = np.gradient(p, axis=0, edge_order=2)
		ds = np.gradient(p, axis=1, edge_order=2)
		n = np.cross(ds, dt)
		outward = p[..., :2] - axis
		flip = (n[..., 0] * outward[..., 0] + n[..., 1] * outward[..., 1]) < 0
		n[flip] *= -1
		n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-9)
		if tile is None:
			uv = np.stack(np.broadcast_arrays(((g + s) / GORES)[None, :], (1 - t)[:, None]), axis=-1)
		else:
			uv = np.stack(np.broadcast_arrays(s[None, :], (t * tile)[:, None]), axis=-1)
		verts.append(p.reshape(-1, 3)); norms.append(n.reshape(-1, 3)); uvs.append(uv.reshape(-1, 2))
		at = lambda i, j: first + i * (cols + 1) + j
		for i in range(rows):
			for j in range(cols):
				tris.append((at(i, j), at(i, j + 1), at(i + 1, j + 1)))
				tris.append((at(i, j), at(i + 1, j + 1), at(i + 1, j)))
		first += (rows + 1) * (cols + 1)
	return np.concatenate(verts), np.concatenate(norms), np.concatenate(uvs), np.array(tris)


def build_part(frame, pos, nrm, uv, faces, name):
	keys = {}
	verts, norms, uvs, tris = [], [], [], []
	planar = uv.size == 0 or all(c[1] < 0 or (uv[c[1]] == 0).all() for f in faces[:64] for c in f)
	for face in faces:
		points = frame.point(np.array([pos[c[0]] for c in face]))
		face_uv = None
		if planar:
			n = np.cross(points[1] - points[0], points[2] - points[0])
			a = int(np.argmax(np.abs(n)))
			face_uv = np.stack((points[:, (a + 1) % 3] / 40.0, points[:, (a + 2) % 3] / 40.0), axis=1)
		tri = []
		for k, corner in enumerate(face):
			n = tuple(np.round(frame.normal(nrm[corner[2]]), 4)) if corner[2] >= 0 else (0, 0, 1)
			t = tuple(np.round(face_uv[k], 5)) if face_uv is not None else (
				(round(uv[corner[1]][0], 5), round(1 - uv[corner[1]][1], 5)) if corner[1] >= 0 else (0, 0))
			key = (corner[0], n, t)
			if key not in keys:
				keys[key] = len(verts)
				verts.append(points[k])
				norms.append(n)
				uvs.append(t)
			tri.append(keys[key])
		if len(set(tri)) == 3:
			tris.append(tri)
	return np.array(verts), np.array(norms, float), np.array(uvs, float), np.array(tris)


def material(finish):
	mat = N.NiMaterialProperty()
	for c in (mat.ambient_color, mat.diffuse_color):
		c.r = c.g = c.b = 1
	spec, gloss = {"canvas": (0.06, 6), "matte": (0.12, 10), "metal": (0.6, 45), "glass": (0.8, 80)}[finish]
	mat.specular_color.r = mat.specular_color.g = mat.specular_color.b = spec
	mat.glossiness = gloss
	mat.alpha = 1
	mat.emit_multi = 1
	return mat


def shader(texture):
	sh = N.BSShaderPPLightingProperty()
	sh.shader_type = N.BSShaderType.SHADERDEFAULT
	sh.shader_flags.sf_specular = 1
	sh.shader_flags.sf_remappable_textures = 1
	sh.shader_flags.sf_z_buffer_test = 1
	sh.shader_flags_2.sf_2_z_buffer_write = 1
	sh.texture_clamp_mode = 3
	sh.environment_map_scale = 1
	ts = sh.texture_set = N.BSShaderTextureSet()
	ts.num_textures = 6
	ts.textures.update_size()
	ts.textures[0] = (TEX + texture + ".dds").encode()
	ts.textures[1] = (TEX + texture + "_n.dds").encode()
	return sh


def stencil():
	st = N.NiStencilProperty()
	st.flags = 19840
	return st


def shape(name, verts, norms, uvs, tris, props):
	s = N.NiTriShape()
	s.name = name.encode()
	s.flags = 14
	s.scale = 1
	s.rotation.set_identity()
	d = s.data = N.NiTriShapeData()
	d.num_vertices = len(verts)
	d.has_vertices = True
	d.vertices.update_size()
	for slot, p in zip(d.vertices, verts):
		slot.x, slot.y, slot.z = map(float, p)
	d.has_normals = True
	d.normals.update_size()
	for slot, n in zip(d.normals, norms):
		slot.x, slot.y, slot.z = map(float, n)
	d.num_uv_sets = 1
	d.uv_sets.update_size()
	for slot, t in zip(d.uv_sets[0], uvs):
		slot.u, slot.v = map(float, t)
	d.set_triangles([tuple(int(i) for i in t) for t in tris])
	s.num_properties = len(props)
	s.properties.update_size()
	for i, p in enumerate(props):
		s.properties[i] = p
	d.update_center_radius()
	s.update_tangent_space()
	return s


def livery_paths(faction):
	paths = {}
	for stem in LIVERY_TEXTURES:
		for suffix in ("", "_n"):
			paths[(TEX + stem + suffix + ".dds").encode()] = (TEX + f"{stem}_{faction}{suffix}.dds").encode()
	return paths


def swap_textures(data, paths):
	swapped = 0
	for block in data.get_global_iterator():
		if isinstance(block, N.BSShaderTextureSet):
			for i, path in enumerate(block.textures):
				if path in paths:
					block.textures[i] = paths[path]
					swapped += 1
	return swapped


def write_liveries():
	base = (OUT / "balloon_onebody.nif").read_bytes()
	for faction in LIVERIES:
		data = N.Data()
		data.read(io.BytesIO(base))
		assert swap_textures(data, livery_paths(faction)) == 4, faction
		stream = io.BytesIO()
		data.write(stream)
		(OUT / f"balloon_{faction}.nif").write_bytes(stream.getvalue())
		#reverting the paths must give back the surplus file byte for byte
		check = N.Data()
		check.read(io.BytesIO(stream.getvalue()))
		swap_textures(check, {v: k for k, v in livery_paths(faction).items()})
		back = io.BytesIO()
		check.write(back)
		assert back.getvalue() == base, f"{faction}: livery changed more than its fabric"
		for path in livery_paths(faction).values():
			assert (ROOT / "mod" / path.decode().replace("\\", "/")).exists(), path


def flame_cards(name, height, half_width, alpha_scale):
	"""three crossed vertical cards rising from the node origin, additive"""
	verts, uvs, tris, colours = [], [], [], []
	for k in range(3):
		a = k * math.pi / 3
		dx, dy = math.cos(a) * half_width, math.sin(a) * half_width
		base = len(verts)
		for (u, v, x, y, z) in ((0, 1, -dx, -dy, 0), (1, 1, dx, dy, 0), (1, 0, dx, dy, height), (0, 0, -dx, -dy, height)):
			verts.append((x, y, z))
			uvs.append((u, v))
			colours.append(alpha_scale)
		tris += [(base, base + 1, base + 2), (base, base + 2, base + 3)]
	mat = N.NiMaterialProperty()
	mat.emissive_color.r = mat.emissive_color.g = mat.emissive_color.b = 1
	mat.alpha = 1
	mat.emit_multi = 1
	nl = N.BSShaderNoLightingProperty()
	nl.shader_type = N.BSShaderType.SHADERNOLIGHTING
	nl.shader_flags.sf_vertex_alpha = 1
	nl.shader_flags.sf_alpha_texture = 1
	nl.shader_flags.sf_remappable_textures = 1
	nl.shader_flags.sf_z_buffer_test = 1
	nl.file_name = (TEX + "balloon_flame.dds").encode()
	nl.texture_clamp_mode = 0
	nl.falloff_start_angle = 1
	nl.falloff_stop_angle = 0
	nl.falloff_start_opacity = 1
	nl.falloff_stop_opacity = 1
	alpha = N.NiAlphaProperty()
	alpha.flags = 4109
	alpha.threshold = 0
	tex = N.NiTexturingProperty()
	tex.flags = 4
	tex.texture_count = 9
	tex.has_base_texture = True
	src = N.NiSourceTexture()
	src.use_external = 1
	src.file_name = nl.file_name
	src.pixel_layout = 6
	src.use_mipmaps = 1
	src.alpha_format = 3
	src.is_static = 1
	tex.base_texture.source = src
	tex.base_texture.flags = 0x3200
	s = shape(name, np.array(verts), np.tile([1.0, 0, 0], (len(verts), 1)), np.array(uvs), np.array(tris),
		[alpha, mat, nl, tex, stencil()])
	d = s.data
	d.has_vertex_colors = True
	d.vertex_colors.update_size()
	for slot, a in zip(d.vertex_colors, colours):
		slot.r = slot.g = slot.b = 1
		slot.a = a
	return s


def streamer(at):
	"""a chain of ##Streamer nodes hanging down -z, one strip each, width along x"""
	root = make_node("##Streamer", tuple(at))
	parent = root
	for i in range(STREAMER_SEGMENTS):
		node = root if i == 0 else make_node(f"##Streamer{i}", (0, 0, -STREAMER_LENGTH))
		if i:
			parent.add_child(node)
		w0 = np.interp(i, (0, STREAMER_SEGMENTS), STREAMER_WIDTH) / 2
		w1 = np.interp(i + 1, (0, STREAMER_SEGMENTS), STREAMER_WIDTH) / 2
		v0, v1 = i / STREAMER_SEGMENTS, (i + 1) / STREAMER_SEGMENTS
		verts = np.array([(-w0, 0, 0), (w0, 0, 0), (w1, 0, -STREAMER_LENGTH), (-w1, 0, -STREAMER_LENGTH)])
		uvs = np.array([(0, v0), (1, v0), (1, v1), (0, v1)])
		node.add_child(shape(f"BalloonStreamer{i}", verts, np.tile([0, 1.0, 0], (4, 1)), uvs, np.array([(0, 1, 2), (0, 2, 3)]),
			[material("canvas"), shader("balloon_streamer"), stencil()]))
		parent = node
	return root


def hull_shape(points, limit=60):
	points = np.asarray(points, float)
	hull = ConvexHull(points)
	ids = list(hull.vertices)
	if len(ids) > limit:
		#farthest point thinning keeps the silhouette, the hull insets a little between picks
		chosen = [ids[int(np.argmax(points[ids, 2]))]]
		dist = np.linalg.norm(points[ids] - points[chosen[0]], axis=1)
		while len(chosen) < limit:
			k = int(np.argmax(dist))
			chosen.append(ids[k])
			dist = np.minimum(dist, np.linalg.norm(points[ids] - points[ids[k]], axis=1))
		ids = chosen
	sub, verts, planes = convex_shape(points[ids], 9)
	return sub, len(verts)


def box_shape(centre, half):
	b = N.bhkBoxShape()
	b.material.material = 9
	b.radius = 0.1
	b.dimensions.x, b.dimensions.y, b.dimensions.z = (h / KHK for h in half)
	b.minimum_size = min(b.dimensions.x, b.dimensions.y, b.dimensions.z)
	t = N.bhkTransformShape()
	t.shape = b
	t.material.material = 9
	t.transform.set_identity()
	t.transform.m_14, t.transform.m_24, t.transform.m_34 = (c / KHK for c in centre)
	return t


def set_body(rig_root, shapes, centre, inertia):
	body = rig_root.collision_object.body
	ls = N.bhkListShape()
	ls.material.material = 9
	ls.num_sub_shapes = len(shapes)
	ls.sub_shapes.update_size()
	for i, s in enumerate(shapes):
		ls.sub_shapes[i] = s
	ls.num_unknown_ints = len(shapes)
	ls.unknown_ints.update_size()
	body.shape = ls
	body.mass = MASS
	body.center.x, body.center.y, body.center.z, body.center.w = centre[0] / KHK, centre[1] / KHK, centre[2] / KHK, 0
	for row in range(1, 4):
		for col in range(1, 5):
			setattr(body.inertia, f"m_{row}{col}", 0)
	for i, value in enumerate(inertia, 1):
		setattr(body.inertia, f"m_{i}{i}", value)
	body.linear_damping = 0
	body.angular_damping = 0.4
	body.max_linear_velocity = 1068
	body.friction = 0.7
	body.restitution = 0.02
	body.quality_type = 5
	body.havok_col_filter.layer = body.havok_col_filter_copy.layer = 35


def fresh_rig(name):
	rig = load(RIG)
	root = rig.roots[0]
	root.name = name.encode()
	rot = find(root, "RotControl")
	for child in list(rot.children):
		if child:
			rot.remove_child(child)
	for child in list(root.children):
		if child and child.name != b"Bip01":
			root.remove_child(child)
	return rig, root, rot


def trim_below(block, top):
	"""The shape again with only the triangles that lie wholly under top."""
	data = block.data
	tris = [(t.v_1, t.v_2, t.v_3) for t in data.triangles]
	kept = [t for t in tris if all(data.vertices[i].z + block.translation.z < top for i in t)]
	used = sorted({i for t in kept for i in t})
	remap = {old: new for new, old in enumerate(used)}
	v = [(data.vertices[i].x, data.vertices[i].y, data.vertices[i].z) for i in used]
	n = [(data.normals[i].x, data.normals[i].y, data.normals[i].z) for i in used]
	uv = [(data.uv_sets[0][i].u, data.uv_sets[0][i].v) for i in used]
	trimmed = shape(block.name.decode(), v, n, uv, [[remap[i] for i in t] for t in kept], list(block.properties))
	trimmed.translation.x, trimmed.translation.y, trimmed.translation.z = block.translation.x, block.translation.y, block.translation.z
	return trimmed


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--report", type=Path, default=OUT / "build_report.json")
	args = parser.parse_args()
	pos, nrm, uv, groups = parse(SOURCE)
	missing = set(groups) - set(PARTS)
	if missing:
		raise SystemExit(f"unmapped materials {sorted(missing)}")
	frame = Frame(pos, groups)
	env_points = frame.point(np.array([pos[c[0]] for f in groups["material_1"] for c in f]))
	axis = np.array([(env_points[:, 0].min() + env_points[:, 0].max()) / 2,
		(env_points[:, 1].min() + env_points[:, 1].max()) / 2])
	seam = gore_seam(env_points, axis)
	z0, z1 = env_points[:, 2].min(), env_points[:, 2].max()

	rig, root, rot = fresh_rig("balloon")
	body = make_node("Body", (0, 0, 0))
	rot.add_child(body)
	envelope = make_node("BalloonEnvelope", (0, 0, 0))
	body.add_child(envelope)
	vent_points = frame.point(np.array([pos[c[0]] for m in ("balenv", "RED") for f in groups[m] for c in f]))
	vent_centre = vent_points.mean(axis=0)
	vent = make_node("##CrownVent", tuple(vent_centre))
	envelope.add_child(vent)

	props = {}
	merged = {}
	skirt_points = frame.point(np.array([pos[c[0]] for f in groups["material_2"] for c in f]))
	skirt_points = skirt_points[skirt_points[:, 2] > SKIRT_FLOOR]
	skirt_axis = (skirt_points[:, :2].min(axis=0) + skirt_points[:, :2].max(axis=0)) / 2
	skirt_fit = fit_gores(skirt_points, skirt_axis, seam, 4)
	skirt_width = 2 * math.pi * float(skirt_fit[0](0.5)) / GORES
	refitted = {
		("envelope", "balloon_envelope", "canvas"): gore_surface(fit_gores(env_points, axis, seam, 30), axis, seam, ENVELOPE_GRID),
		("mouth", "balloon_mouth", "canvas"): gore_surface(skirt_fit, skirt_axis, seam, SKIRT_GRID,
			tile=(skirt_fit[3] - skirt_fit[2]) / skirt_width),
	}
	for key, (v, n, t, tr) in refitted.items():
		merged[key] = [[v], [n], [t], [tr], len(v)]
	for mat_name, faces in groups.items():
		part = PARTS[mat_name]
		if part is None:
			continue
		if mat_name == "material_1":
			continue
		if mat_name == "material_2":
			faces = [f for f in faces if max(frame.point(pos[c[0]])[2] for c in f) < SKIRT_FLOOR]
			part = ("burner", "balloon_burner", "metal")
		group, texture, finish = part
		v, n, t, tr = build_part(frame, pos, nrm, uv, faces, mat_name)
		key = (group, texture, finish)
		bucket = merged.setdefault(key, [[], [], [], [], 0])
		bucket[0].append(v); bucket[1].append(n); bucket[2].append(t); bucket[3].append(tr + bucket[4])
		bucket[4] += len(v)
	counts = {}
	for (group, texture, finish), (vs, ns, ts, trs, _) in merged.items():
		v = np.concatenate(vs); n = np.concatenate(ns); t = np.concatenate(ts); tr = np.concatenate(trs)
		if (texture, finish) not in props:
			props[(texture, finish)] = (material(finish), texture)
		mat, tex = props[(texture, finish)]
		#bs shader render passes cache a geometry pointer, so each shape owns its shader
		plist = [mat, shader(tex)] + ([stencil()] if group in DOUBLE_SIDED else [])
		label = "Balloon" + group.capitalize() + ("" if texture == "balloon_" + group else texture[8:].capitalize())
		parent = body
		if group == "vent":
			v = v - vent_centre
			parent = vent
		elif group in ENVELOPE_GROUPS:
			parent = envelope
		parent.add_child(shape(label, v, n, t, tr, plist))
		counts[label] = int(len(tr))

	cables = np.concatenate(merged[("cables", "balloon_cable", "metal")][0])
	starboard = cables[(cables[:, 0] > 0) & (cables[:, 1] < 0)]
	low, high = starboard[starboard[:, 2] < 200].mean(axis=0), starboard[starboard[:, 2] > 300].mean(axis=0)
	tie = low + (high - low) * STREAMER_TIE
	body.add_child(streamer(tie))

	burner = frame.point(np.array([pos[c[0]] for f in groups["RedBurnerSteel"] for c in f]))
	nozzle = np.array([burner[:, 0].mean(), burner[:, 1].mean(), burner[:, 2].max() + 2])
	mouth = z0
	flame_len = (mouth - nozzle[2]) * 0.92
	flame = make_node("##BurnerFlame", tuple(nozzle))
	flame.scale = 0.001
	flame.add_child(flame_cards("BurnerFlameOuter", flame_len, 48, 0.85))
	flame.add_child(flame_cards("BurnerFlameCore", flame_len * 0.6, 22, 1.0))
	body.add_child(flame)
	pilot = make_node("##PilotFlame", tuple(nozzle))
	pilot.scale = 0.001
	pilot.add_child(flame_cards("PilotFlameCards", 26, 5, 0.9))
	body.add_child(pilot)

	basket = frame.point(np.array([pos[c[0]] for f in groups["material_4"] for c in f]))
	floor = frame.point(np.array([pos[c[0]] for f in groups["material_3"] for c in f]))
	floor_top = float(floor[:, 2].max())
	rim = float(basket[:, 2].max())
	half = (basket[:, :2].max(axis=0) - basket[:, :2].min(axis=0)) / 2
	for name, at in (("HoverSeat", (PILOT[0], PILOT[1], floor_top)), ("ProjectileNode", (half[0], 0, rim)),
			("BalloonBurnerAnchor", tuple(nozzle)), ("BalloonMouth", (axis[0], axis[1], mouth))):
		body.add_child(make_node(name, at))

	env_hull, env_verts = hull_shape(env_points)
	shapes = [box_shape((0, 0, rim / 2), (half[0], half[1], rim / 2)), env_hull]
	#the basket carries the mass, the envelope's own weight is a fifth of it
	centre = (0, 0, rim * 0.6)
	set_body(root, shapes, centre, (900, 900, 700))
	OUT.mkdir(parents=True, exist_ok=True)
	with open(OUT / "balloon_onebody.nif", "wb") as f:
		rig.write(f)

	#wreck: the basket alone, everything scorched
	wreck_rig, wreck_root, wreck_rot = fresh_rig("balloon_wreck")
	data = N.Data()
	with open(OUT / "balloon_onebody.nif", "rb") as f:
		data.read(f)
	src_body = find(data.roots[0], "Body")
	src_root = data.roots[0]
	find(src_root, "RotControl").remove_child(src_body)
	wreck_rot.add_child(src_body)
	for child in list(src_body.children):
		if child and child.name.decode() in WRECK_DROPPED:
			src_body.remove_child(child)
		elif child and child.name.decode() in WRECK_TRIMMED:
			src_body.remove_child(child)
			src_body.add_child(trim_below(child, rim + 4))
	seen = set()
	for block in wreck_root.tree():
		if isinstance(block, N.NiMaterialProperty) and id(block) not in seen:
			seen.add(id(block))
			for c in (block.diffuse_color, block.ambient_color):
				c.r *= 0.32; c.g *= 0.3; c.b *= 0.28
			block.specular_color.r = block.specular_color.g = block.specular_color.b = 0.05
	#the basket is all that is left
	set_body(wreck_root, [box_shape((0, 0, rim / 2), (half[0], half[1], rim / 2))], (0, 0, 30), (900, 900, 700))
	with open(OUT / "balloon_wreck.nif", "wb") as f:
		wreck_rig.write(f)

	write_liveries()

	allpts = np.concatenate([basket, env_points])
	lo = np.floor(allpts.min(axis=0)).astype(int)
	hi = np.ceil(allpts.max(axis=0)).astype(int)
	report = {
		"source": str(SOURCE.relative_to(ROOT)),
		"source_sha256": hashlib.sha256(SOURCE.read_bytes()).hexdigest(),
		"scale": SCALE, "mass": MASS, "gores": GORES,
		"bounds": [int(lo[0]), int(lo[1]), 0, int(hi[0]), int(hi[1]), int(hi[2])],
		"basket_half": [round(float(h), 1) for h in half], "floor_top": round(floor_top, 1), "rim": round(rim, 1),
		"nozzle": [round(float(x), 1) for x in nozzle], "mouth_z": round(float(mouth), 1), "crown_z": round(float(z1), 1),
		"envelope_axis": [round(float(x), 1) for x in axis], "envelope_radius": round(float(np.max(np.hypot(*(env_points[:, :2] - axis).T))), 1),
		"gore_seam_deg": round(math.degrees(seam), 2), "flame_length": round(float(flame_len), 1),
		"envelope_hull_vertices": env_verts, "vent_centre": [round(float(x), 1) for x in vent_centre],
		"streamer_tie": [round(float(x), 1) for x in tie],
		"triangles": counts,
	}
	args.report.write_text(json.dumps(report, indent=2) + "\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
