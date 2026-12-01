"""Cargo piles for the cart bed: crates and sacks in five stages, one shown by stored weight."""
import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_alien_craft import Mesh, make_shape, clone_block
from add_tire_fx_nodes import make_node

FLOOR_Z = 43.0
BED_X = (-66.0, 109.0)
BED_Y = (-43.0, 43.0)
#the load grows out from above the axle, the top layer only at the last stage
STAGES = (20, 40, 60, 80, 100)
COUNTS = (3, 7, 11, 15, 20)
GROW_FROM = (40.0, 0.0)
CRATE = (30.0, 30.0, 26.0)
SACK = (32.0, 24.0, 14.0)
WOOD = (b'textures\\drivables\\cart_wooden_d.dds', b'textures\\drivables\\cart_wooden_n.dds')
BURLAP = (b'textures\\clutter\\sandbag\\sandbag.dds', b'textures\\clutter\\sandbag\\sandbag_n.dds')
#plank window of the cart sheet, a 30 unit face spans one window
WOOD_U, WOOD_V, WOOD_SPAN, WOOD_FACE = 0.03, (0.05, 0.6), 0.37, 30.0
#single sandbag strips of the vanilla sheet
SACK_UV = (((0.03, 0.44), (0.77, 0.98)), ((0.53, 0.97), (0.77, 0.98)))


def yaw(points, angle):
	c, s = np.cos(angle), np.sin(angle)
	return points @ np.array([[c, s, 0], [-s, c, 0], [0, 0, 1]])


def crate(rng, centre, angle):
	sx, sy, sz = (np.array(CRATE) * rng.uniform(0.85, 1.1, 3)) / 2
	faces = (
		((1, 0, 0), (0, 1, 0), (0, 0, 1)), ((-1, 0, 0), (0, -1, 0), (0, 0, 1)),
		((0, 1, 0), (-1, 0, 0), (0, 0, 1)), ((0, -1, 0), (1, 0, 0), (0, 0, 1)),
		((0, 0, 1), (1, 0, 0), (0, 1, 0)), ((0, 0, -1), (1, 0, 0), (0, -1, 0)))
	half = np.array([sx, sy, sz])
	positions, normals, uvs, tris = [], [], [], []
	for normal, right, up in faces:
		normal, right, up = map(np.array, (normal, right, up))
		width, height = np.abs(right) @ half, np.abs(up) @ half
		v0 = rng.uniform(*WOOD_V)
		base = len(positions)
		for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
			positions.append(normal * (np.abs(normal) @ half) + right * a * width + up * b * height)
			normals.append(normal)
			uvs.append((WOOD_U + (a + 1) * width / WOOD_FACE * WOOD_SPAN, v0 + (b + 1) * height / WOOD_FACE * WOOD_SPAN))
		tris += [(base, base + 1, base + 2), (base, base + 2, base + 3)]
	return (yaw(np.array(positions), angle) + centre, yaw(np.array(normals, dtype=float), angle),
		np.array(uvs), np.array(tris), sz * 2)


def sack(rng, centre, angle):
	a, b, c = np.array(SACK) * rng.uniform(0.9, 1.1, 3)
	rings, segments = 7, 14
	uv_window = SACK_UV[rng.integers(2)]
	positions, uvs = [], []
	for i in range(rings + 1):
		t = i / rings
		lat = (t - 0.5) * np.pi
		for j in range(segments + 1):
			lon = j / segments * 2 * np.pi
			x, y, z = a * np.cos(lat) * np.cos(lon), b * np.cos(lat) * np.sin(lon), c * np.sin(lat)
			#a sack slumps, flat underneath with a full belly above
			z = z * 0.35 if z < 0 else z
			positions.append((x, y, z + c * 0.35))
			uvs.append((np.interp(j / segments, (0, 1), uv_window[0]), np.interp(t, (0, 1), uv_window[1])))
	tris = []
	for i in range(rings):
		for j in range(segments):
			p, q = i * (segments + 1) + j, (i + 1) * (segments + 1) + j
			tris += [(p, q, p + 1), (p + 1, q, q + 1)]
	positions, tris = np.array(positions), np.array(tris)
	face = positions[tris]
	cross = np.cross(face[:, 1] - face[:, 0], face[:, 2] - face[:, 0])
	normals = np.zeros_like(positions)
	for k in range(3):
		np.add.at(normals, tris[:, k], cross)
	normals /= np.maximum(np.linalg.norm(normals, axis=1), 1e-9)[:, None]
	return yaw(positions, angle) + centre, yaw(normals, angle), np.array(uvs), tris, c * 1.35


def layout(rng):
	columns = np.linspace(BED_X[0] + 22, BED_X[1] - 22, 4)
	rows = (BED_Y[0] + 22, BED_Y[1] - 22)
	cells = [(x, y) for x in columns for y in rows]
	cells.sort(key=lambda cell: (cell[0] - GROW_FROM[0]) ** 2 + (cell[1] - GROW_FROM[1]) ** 2)
	plan = [(cell, 0) for cell in cells] + [(cell, 1) for cell in cells] + [(cell, 2) for cell in cells[:4]]
	return plan[:COUNTS[-1]]


def build_items():
	rng = np.random.default_rng(48)
	support = {}
	items = []
	for (x, y), layer in layout(rng):
		#checkerboard of crates and sacks, each layer the other way round
		kind = sack if (layer == 2 or (round(x / 44) + (y > 0) + layer) % 2) else crate
		base = support.get((x, y), FLOOR_Z)
		jitter = rng.uniform(-3, 3, 2)
		angle = rng.uniform(-0.25, 0.25) + (np.pi / 2 if rng.uniform() < 0.3 else 0)
		positions, normals, uvs, tris, height = kind(rng, (x + jitter[0], y + jitter[1], 0), angle)
		lift = base - positions[:, 2].min() if kind is crate else base
		low, high = positions.min(axis=0), positions.max(axis=0)
		#nothing hangs over the bed walls
		shift = (max(0, BED_X[0] - low[0]) + min(0, BED_X[1] - high[0]), max(0, BED_Y[0] - low[1]) + min(0, BED_Y[1] - high[1]), lift)
		items.append((kind, positions + shift, normals, uvs, tris))
		support[(x, y)] = base + height
	return items


def textured(properties, name, textures):
	props = []
	for source in properties:
		prop = clone_block(source)
		if isinstance(prop, N.BSShaderPPLightingProperty):
			prop.texture_set = clone_block(prop.texture_set)
			prop.texture_set.textures[0], prop.texture_set.textures[1] = textures
		else:
			prop.name = name.encode('ascii')
		props.append(prop)
	return props


def merged(label, parts, properties):
	positions, normals, uvs, tris, offset = [], [], [], [], 0
	for _, p, n, uv, t in parts:
		positions.append(p); normals.append(n); uvs.append(uv); tris.append(t + offset)
		offset += len(p)
	mesh = Mesh(label, np.vstack(positions), np.vstack(normals), None, np.vstack(uvs), np.vstack(tris), properties)
	return make_shape(label, mesh)


def attach_piles(body, properties):
	items = build_items()
	for percent, count in zip(STAGES, COUNTS):
		node = make_node('CargoPile%d' % percent, (0, 0, 0))
		#hidden in the file, the runtime shows the stage the stored weight reaches
		node.flags = 15
		chosen = items[:count]
		for kind, name, textures in ((crate, 'crates', WOOD), (sack, 'sacks', BURLAP)):
			parts = [item for item in chosen if item[0] is kind]
			if parts:
				node.add_child(merged('CargoPile%d%s' % (percent, name.capitalize()), parts,
					textured(properties, 'cart_' + name, textures)))
		body.add_child(node)
	return dict(stages=dict(zip(STAGES, COUNTS)), items=len(items))
