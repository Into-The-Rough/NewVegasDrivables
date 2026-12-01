import hashlib
import io
import math
import pickle
import re
import struct
import sys
import zlib
from pathlib import Path

import numpy as np
from numba import njit
from scipy.spatial import ConvexHull, cKDTree

from road_network.geometry import N
from road_network.plugin_cache import contribution

#drivables/RoadObstacles.h kLargest, the runtime reads a footprint no longer than this as one box at its reference
kLargest = 1600.0
#drivables/RoadsideGround.h kRollingNormal, a collision face this near level is a floor a wheel rolls up, a steeper face is a wall
kFloorNormal = .85
#drivables/SceneQueries.cpp ground probe, a ride stands on the highest floor within this above it
kProbeAbove = 120.0
#a face is held against the ground under it in pieces no longer than this in plan
kFloorPiece = 64.0
kKinds = ('STAT', 'MSTT')
kDeleted = 0x20
kDisabled = 0x800
#a navmesh boundary edge this close to a placed static's footprint is cut by the static, not the terrain
kCutReach = 100.0
#src/LaneRoad.h kStep and kHeadroom, a static the runtime sees as a blocker stands in this band above the road
kStep = 25.0
kHeadroom = 200.0
#havok vertices are stored at one seventh of the render scale
kHavokScale = 7.0
kMotionKeyframed = 6
kMotionFixed = 7
#layers whose bodies the engine moves: clutter, weapon, props, small and large debris
kMovingLayers = {4, 5, 10, 19, 20}


def road_surface_model(model):
	"""drivables/RoadSurfaceModel.h"""
	lower = model.lower().replace('/', '\\')
	if lower.startswith('landscape\\roads\\'):
		return True
	return lower.startswith('scol\\') and 'road' in lower[5:]


def _plugin_bounds(name, path, PluginFile):
	from road_network.sources import identity
	plugin = PluginFile(str(path))
	raw = Path(path).read_bytes()
	table = {}
	for kind in kKinds:
		for fid in plugin.type_index[kind]:
			try:
				key = identity(name, plugin.masters, fid)
			except ValueError:
				continue
			info = plugin.records[fid]
			body = raw[info.offset + 24:info.offset + 24 + info.data_size]
			if info.flags & 0x40000:
				body = zlib.decompress(body[4:])
			fields = {s.type: s.data for s in plugin._parse_subrecords(body)}
			obnd = list(struct.unpack('<6h', fields['OBND'])) if len(fields.get('OBND', b'')) == 12 else None
			table[key] = (kind, obnd)
	return table


def static_bounds(db, espfmt, cache, keys):
	"""each base's record type and OBND from the plugin whose edit of it wins, STAT and MSTT only"""
	sys.path.insert(0, str(espfmt))
	from espfmt.parser import PluginFile
	inputs = {s['name'].lower(): s for s in db['inputs']}
	sources = {db['bases'][k]['source'].lower() for k in keys if k in db['bases']}
	tables = {}
	for source in sources:
		s = inputs[source]
		tables[source] = contribution(cache, 'bounds-v1', s['name'], s['sha256'], lambda: _plugin_bounds(s['name'], s['path'], PluginFile))
	result = {}
	for key in keys:
		base = db['bases'].get(key)
		if base and key in tables.get(base['source'].lower(), {}):
			result[key] = tables[base['source'].lower()][key]
	return result


def _header_collision(blob):
	return bool(re.search(rb'bhk\w*CollisionObject', blob[:4096]))


def collision_flags(db, assets, models, cache):
	"""whether each model carries havok collision anywhere, by its block type list, None when it cannot be read"""
	path = Path(cache) / 'collision-flags-v1.pickle'
	known = pickle.load(path.open('rb')) if path.exists() else {}
	tag = db.get('profile_hash', '')
	result, changed = {}, False
	for model in models:
		key = (tag, model.lower())
		if key not in known:
			blob, _, _ = assets.mesh(model)
			assets.cache.pop('meshes/' + model.replace('\\', '/').lower(), None)
			known[key] = _header_collision(blob) if blob else None
			changed = True
		result[model.lower()] = known[key]
	if changed:
		partial = path.with_suffix('.partial')
		pickle.dump(known, partial.open('wb'))
		partial.replace(path)
	return result


def placed_statics(db, assets, world, espfmt, cache):
	"""every enabled STAT and MSTT reference in a world that is not the road itself, its footprint, whether its model
	carries collision and whether the runtime obstacle reader takes it as a box (read): bounds valid and no longer than
	kLargest"""
	refs = []
	for key, ref in db['refs'].items():
		if ref.get('world') != world or ref['flags'] & (kDeleted | kDisabled):
			continue
		base = db['bases'].get(ref.get('base'))
		if base and 'model' in base and not road_surface_model(base['model']):
			refs.append(key)
	bounds = static_bounds(db, espfmt, cache, sorted({db['refs'][k]['base'] for k in refs}))
	rows = []
	for key in refs:
		ref = db['refs'][key]
		record = bounds.get(ref['base'])
		if not record or record[0] not in kKinds:
			continue
		scale = ref['scale'] if math.isfinite(ref['scale']) and ref['scale'] > 0 else 1.0
		obnd = np.asarray(record[1] or [0] * 6, float)
		read = bool(record[1]) and not np.any(obnd[3:] <= obnd[:3]) and max(obnd[3] - obnd[0], obnd[4] - obnd[1]) * scale <= kLargest
		rows.append((key, ref, record, scale, read))
	flags = collision_flags(db, assets, sorted({db['bases'][r[1]['base']]['model'] for r in rows}), cache)
	pose = np.asarray([r[1]['pose'] for r in rows], float).reshape(-1, 6)
	scale = np.asarray([r[3] for r in rows], float)
	obnd = np.asarray([r[2][1] or [0] * 6 for r in rows], float).reshape(-1, 6) * scale[:, None]
	radius = np.hypot(np.maximum(np.abs(obnd[:, 0]), np.abs(obnd[:, 3])), np.maximum(np.abs(obnd[:, 1]), np.abs(obnd[:, 4])))
	return dict(keys=[r[0] for r in rows], base=[r[1]['base'] for r in rows], pose=pose, scale=scale, obnd=obnd, radius=radius,
		bounds=[list(r[2][1] or []) for r in rows], read=np.asarray([r[4] for r in rows], dtype=bool).reshape(-1),
		conditional=np.asarray([bool(r[1].get('conditional')) for r in rows]),
		solid=np.asarray([flags.get(db['bases'][r[1]['base']]['model'].lower()) is True for r in rows]))


def local(points, pose):
	"""world plan points in a reference's turned frame, the engine turns z clockwise"""
	d = points[..., :2] - pose[:2]
	c, s = math.cos(pose[5]), math.sin(pose[5])
	return np.stack((d[..., 0] * c - d[..., 1] * s, d[..., 0] * s + d[..., 1] * c), axis=-1)


def cut_edges(edges, statics, reach=kCutReach):
	"""navmesh boundary edges lying within reach of the footprint of a solid placed static the runtime reads as a blocker
	there, its box reaching into the band above the edge a ride needs clear"""
	cut = np.zeros(len(edges), dtype=bool)
	if statics is None or not len(edges):
		return cut
	solid = np.flatnonzero(statics['solid'] & statics.get('read', True))
	if not len(solid):
		return cut
	pose, obnd, radius = statics['pose'][solid], statics['obnd'][solid], statics['radius'][solid]
	tree = cKDTree(pose[:, :2])
	middle = edges.mean(axis=1)
	half = np.linalg.norm(edges[:, 1, :2] - edges[:, 0, :2], axis=1) / 2
	widest = float(radius.max())
	for i, near in enumerate(tree.query_ball_point(middle[:, :2], half + reach + widest)):
		if not near:
			continue
		count = int(np.ceil(half[i] * 2 / 16)) + 1
		line = edges[i, 0] + (edges[i, 1] - edges[i, 0]) * np.linspace(0, 1, count)[:, None]
		for j in near:
			box = obnd[j]
			z = pose[j, 2]
			if z + box[5] < middle[i, 2] + kStep or z + box[2] > middle[i, 2] + kHeadroom:
				continue
			p = local(line, pose[j])
			gap = np.hypot(np.maximum(0, np.maximum(box[0] - p[:, 0], p[:, 0] - box[3])),
				np.maximum(0, np.maximum(box[1] - p[:, 1], p[:, 1] - box[4])))
			if gap.min() <= reach:
				cut[i] = True
				break
	return cut


def _quaternion(q):
	x, y, z, w = q.x, q.y, q.z, q.w
	return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
		[2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
		[2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _node_matrix(block):
	m = np.eye(4)
	r = block.rotation
	m[:3, :3] = [[r.m_11, r.m_21, r.m_31], [r.m_12, r.m_22, r.m_32], [r.m_13, r.m_23, r.m_33]]
	m[:3, :3] *= block.scale
	m[:3, 3] = [block.translation.x, block.translation.y, block.translation.z]
	return m


def _circle(centre, radius, count=8):
	angles = np.linspace(0, 2 * np.pi, count, endpoint=False)
	ring = np.stack((np.cos(angles), np.sin(angles), np.zeros(count)), axis=1) * radius
	return np.vstack([centre + ring + (0, 0, dz) for dz in (-radius, radius)])


def _pieces(shape, matrix, out):
	"""each convex sub shape as a point cloud, each mesh as its triangles, in the model's frame"""
	if shape is None:
		return
	name = shape.__class__.__name__

	def placed(points):
		return (np.c_[points, np.ones(len(points))] @ matrix.T)[:, :3]
	if name == 'bhkMoppBvTreeShape':
		_pieces(shape.shape, matrix, out)
	elif name in ('bhkListShape', 'bhkConvexListShape'):
		for child in shape.sub_shapes:
			_pieces(child, matrix, out)
	elif name in ('bhkConvexTransformShape', 'bhkTransformShape'):
		m = shape.transform
		t = np.array([[m.m_11, m.m_12, m.m_13, m.m_14 * kHavokScale], [m.m_21, m.m_22, m.m_23, m.m_24 * kHavokScale],
			[m.m_31, m.m_32, m.m_33, m.m_34 * kHavokScale], [0, 0, 0, 1]])
		_pieces(shape.shape, matrix @ t, out)
	elif name == 'bhkBoxShape':
		d = np.array([shape.dimensions.x, shape.dimensions.y, shape.dimensions.z]) * kHavokScale
		corners = np.array([[sx, sy, sz] for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)]) * d
		out.append(('convex', placed(corners)))
	elif name == 'bhkConvexVerticesShape':
		points = np.array([[v.x, v.y, v.z] for v in shape.vertices]) * kHavokScale
		if len(points):
			out.append(('convex', placed(points)))
	elif name == 'bhkSphereShape':
		out.append(('convex', placed(_circle(np.zeros(3), shape.radius * kHavokScale))))
	elif name == 'bhkCapsuleShape':
		r = shape.radius * kHavokScale
		a = np.array([shape.first_point.x, shape.first_point.y, shape.first_point.z]) * kHavokScale
		b = np.array([shape.second_point.x, shape.second_point.y, shape.second_point.z]) * kHavokScale
		out.append(('convex', placed(np.vstack((_circle(a, r), _circle(b, r))))))
	elif name == 'bhkMultiSphereShape':
		for sphere in shape.spheres:
			c = np.array([sphere.center.x, sphere.center.y, sphere.center.z]) * kHavokScale
			out.append(('convex', placed(_circle(c, sphere.radius * kHavokScale))))
	elif name == 'bhkPackedNiTriStripsShape':
		verts = np.array([[v.x, v.y, v.z] for v in shape.data.vertices]) * kHavokScale
		tris = np.array([[t.triangle.v_1, t.triangle.v_2, t.triangle.v_3] for t in shape.data.triangles], dtype=int).reshape(-1, 3)
		if len(verts) and len(tris):
			out.append(('mesh', placed(verts)[tris]))
	elif name == 'bhkNiTriStripsShape':
		for strips in shape.strips_data:
			verts = np.array([[v.x, v.y, v.z] for v in strips.vertices])
			tris = np.array(list(strips.get_triangles()), dtype=int).reshape(-1, 3)
			if len(verts) and len(tris):
				out.append(('mesh', placed(verts)[tris]))
	else:
		out.append(('unknown', None))


def read_collision(blob):
	"""the model's collision on its root and the root's children: (bodies, pieces) with each body's motion system and
	layer, pieces as ('convex', points) or ('mesh', triangles) in the root's frame. None when the model cannot be read"""
	try:
		nif = N.Data()
		nif.read(io.BytesIO(blob))
	except Exception:
		return None
	root = nif.roots[0] if nif.roots else None
	if root is None:
		return None
	bodies, pieces = [], []
	owners = [(root, np.eye(4))] + [(child, _node_matrix(child)) for child in getattr(root, 'children', []) if child is not None]
	for node, matrix in owners:
		holder = getattr(node, 'collision_object', None)
		if holder is None:
			continue
		body = getattr(holder, 'body', None)
		if body is None:
			bodies.append(dict(motion=None, layer=None))
			continue
		local_matrix = matrix.copy()
		if body.__class__.__name__ == 'bhkRigidBodyT':
			t = np.eye(4)
			t[:3, :3] = _quaternion(body.rotation)
			t[:3, 3] = np.array([body.translation.x, body.translation.y, body.translation.z]) * kHavokScale
			local_matrix = matrix @ t
		filter_ = getattr(body, 'havok_col_filter', None)
		bodies.append(dict(motion=int(getattr(body, 'motion_system', 0)), layer=int(filter_.layer) if filter_ is not None else None))
		_pieces(body.shape, local_matrix, pieces)
	return bodies, pieces


def fixed(bodies):
	"""no body the engine simulates: every one fixed or keyframed and none on a layer the engine moves"""
	return all(b['motion'] in (kMotionFixed, kMotionKeyframed) and b['layer'] not in kMovingLayers for b in bodies)


def _rotation(angles):
	from road_network.geometry import rotation
	return rotation(angles)


def _band_points(points, low, high):
	"""a convex cloud's points between two heights: its points inside and every pair's crossings of the two planes"""
	inside = points[(points[:, 2] >= low) & (points[:, 2] <= high)]
	extra = []
	a, b = np.triu_indices(len(points), 1)
	pa, pb = points[a], points[b]
	dz = pb[:, 2] - pa[:, 2]
	for level in (low, high):
		with np.errstate(divide='ignore', invalid='ignore'):
			t = (level - pa[:, 2]) / dz
		take = np.isfinite(t) & (t >= 0) & (t <= 1)
		extra.append(pa[take] + (pb[take] - pa[take]) * t[take, None])
	return np.vstack([inside] + extra)


def _clip(triangle, low, high):
	"""a triangle cut to the slab between two heights, its polygon's points"""
	polygon = list(triangle)
	for level, keep in ((low, lambda z: z >= low), (high, lambda z: z <= high)):
		result = []
		for k in range(len(polygon)):
			p, q = polygon[k], polygon[(k + 1) % len(polygon)]
			if keep(p[2]):
				result.append(p)
			if keep(p[2]) != keep(q[2]):
				result.append(p + (q - p) * (level - p[2]) / (q[2] - p[2]))
		polygon = result
		if not polygon:
			break
	return np.asarray(polygon).reshape(-1, 3)


def _hull(points):
	points = np.unique(np.round(points[:, :2], 1), axis=0)
	if len(points) < 3:
		return None
	try:
		hull = ConvexHull(points)
	except Exception:
		return None
	return points[hull.vertices]


def _components(polygons):
	"""polygons that touch, joined, by shared rounded corners"""
	parent = list(range(len(polygons)))

	def find(i):
		while parent[i] != i:
			parent[i] = parent[parent[i]]
			i = parent[i]
		return i
	owner = {}
	for i, polygon in enumerate(polygons):
		for point in map(tuple, np.round(polygon, 0)):
			if point in owner:
				parent[find(i)] = find(owner[point])
			else:
				owner[point] = i
	groups = {}
	for i in range(len(polygons)):
		groups.setdefault(find(i), []).append(polygons[i])
	return list(groups.values())


def slice_hulls(pieces, pose, scale, low, high):
	"""plan hulls of the collision between two world heights, in the reference's turned frame divided by its scale, so
	a hull point p stands in the world at the position plus p times the scale turned clockwise by z"""
	turn = _rotation(pose[3:])
	hulls = []
	for kind, data in pieces:
		if kind == 'unknown':
			return None
		if kind == 'convex':
			world = data @ turn.T * scale + pose[:3]
			band = _band_points(world, low, high)
			hull = _hull(local(band, pose) / scale) if len(band) else None
			if hull is not None:
				hulls.append(hull)
		else:
			world = data @ turn.T * scale + pose[:3]
			low_z, high_z = world[:, :, 2].min(1), world[:, :, 2].max(1)
			take = np.flatnonzero((high_z >= low) & (low_z <= high))
			polygons = [p for p in (_clip(world[k], low, high) for k in take) if len(p)]
			for group in _components(polygons):
				hull = _hull(local(np.vstack(group), pose) / scale)
				if hull is not None:
					hulls.append(hull)
	return [h.round(1).tolist() for h in hulls]


class Obstacles(list):
	"""the outlines footprints() makes, and the walls and floors walls() reads beside them, each point's room measured
	to the outlines and to the walls over the floor it stands on"""

	def __init__(self, outlines=(), walls=None, floors=None):
		super().__init__(outlines)
		self.walls = np.empty((0, 3, 3)) if walls is None else walls
		self.floors = np.empty((0, 3, 3)) if floors is None else floors


def _model_pieces(db, assets, models, base):
	model = db['bases'][base]['model']
	if model.lower() not in models:
		blob, _, _ = assets.mesh(model)
		assets.cache.pop('meshes/' + model.replace('\\', '/').lower(), None)
		read = read_collision(blob) if blob else None
		models[model.lower()] = None if read is None else read[1] if fixed(read[0]) else []
	return models[model.lower()]


def footprints(db, assets, statics, floor, low, high, models=None, ground=None, cache=None):
	"""the plan outline, at the height of the ground under it, of each solid placed static's fixed collision in the band a
	ride needs clear above that ground, for statics the runtime reads as a box reaching into the box. floor gives the
	ground height under points. models keeps each model's collision between calls. A static whose collision cannot be read
	stands by its bounds. With ground, the walls and floors of every other solid static come with the outlines, cache
	keeping their models' collision on disk"""
	models = {} if models is None else models
	result = Obstacles() if ground is None else Obstacles([], *walls(db, assets, statics, ground, low, high, models, cache=cache))
	pose, scale, radius, obnd = statics['pose'], statics['scale'], statics['radius'], statics['obnd']
	near = np.flatnonzero(statics['solid'] & statics.get('read', True) & np.all(pose[:, :2] + radius[:, None] >= low, axis=1)
		& np.all(pose[:, :2] - radius[:, None] <= high, axis=1))
	if not len(near):
		return result
	ground = floor(pose[near, :3].copy())
	for i, under in zip(near, ground):
		under = float(under) if math.isfinite(under) else float(pose[i, 2])
		pieces = _model_pieces(db, assets, models, statics['base'][i])
		hulls = slice_hulls(pieces, pose[i], scale[i], under + kStep, under + kHeadroom) if pieces is not None else None
		if hulls is None:
			box = obnd[i]
			if pose[i, 2] + box[5] < under + kStep or pose[i, 2] + box[2] > under + kHeadroom:
				continue
			hulls = [np.array([[box[0], box[1]], [box[3], box[1]], [box[3], box[4]], [box[0], box[4]]]) / scale[i]]
		c, s = math.cos(pose[i, 5]), math.sin(pose[i, 5])
		for hull in hulls:
			h = np.asarray(hull, float) * scale[i]
			world = np.column_stack((pose[i, 0] + h[:, 0] * c + h[:, 1] * s, pose[i, 1] - h[:, 0] * s + h[:, 1] * c,
				np.full(len(h), under)))
			result.append(world)
	return result


def _hull_faces(points):
	for options in ('', 'QJ'):
		try:
			return points[ConvexHull(points, qhull_options=options or None).simplices]
		except Exception:
			continue
	return np.empty((0, 3, 3))


def _model_faces(db, assets, models, base, cache):
	"""the model's fixed collision as triangles in its own frame, a convex piece by its hull, none when the engine moves
	its bodies, None when it cannot be read. kept under cache by the model's content"""
	model = db['bases'][base]['model']
	key = ('faces', model.lower())
	if key in models:
		return models[key]
	blob, _, _ = assets.mesh(model)
	assets.cache.pop('meshes/' + model.replace('\\', '/').lower(), None)
	path = Path(cache) / f'faces-v1-{hashlib.sha256(blob).hexdigest()}.npz' if cache is not None and blob else None
	if path is not None and path.exists():
		with np.load(path) as saved:
			faces = saved['faces'] if saved['read'] else None
	else:
		read = read_collision(blob) if blob else None
		pieces = None if read is None else read[1] if fixed(read[0]) else []
		faces = None
		if pieces is not None and all(kind != 'unknown' for kind, _ in pieces):
			faces = np.concatenate([data if kind == 'mesh' else _hull_faces(data) for kind, data in pieces] or [np.empty((0, 3, 3))])
		if path is not None:
			np.savez(path, faces=np.empty((0, 3, 3)) if faces is None else faces, read=faces is not None)
	models[key] = faces
	return faces


def _box_faces(bounds):
	if len(bounds) != 6:
		return np.empty((0, 3, 3))
	b = np.asarray(bounds, float)
	return _hull_faces(np.array([[x, y, z] for x in (b[0], b[3]) for y in (b[1], b[4]) for z in (b[2], b[5])]))


def _split(triangles, longest):
	"""triangles cut in four until no edge is longer than longest in plan, and the triangle each piece came from"""
	done, origin = [], []
	source = np.arange(len(triangles))
	while len(triangles):
		short = np.linalg.norm(triangles[:, :, :2] - np.roll(triangles[:, :, :2], 1, axis=1), axis=2).max(1) <= longest
		done.append(triangles[short])
		origin.append(source[short])
		a, b, c = (triangles[~short, k] for k in range(3))
		ab, bc, ca = (a + b) / 2, (b + c) / 2, (c + a) / 2
		triangles = np.concatenate([np.stack(q, axis=1) for q in ((a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca))])
		source = np.tile(source[~short], 4)
	if not done:
		return np.empty((0, 3, 3)), np.empty(0, dtype=int)
	return np.concatenate(done), np.concatenate(origin)


@njit(cache=True)
def _met(points, terrain, low, high, triangles, rows, offsets, indices):
	result = (terrain >= low) & (terrain <= high)
	for i in range(len(points)):
		if result[i] or rows[i] < 0:
			continue
		for index in indices[offsets[rows[i]]:offsets[rows[i] + 1]]:
			a, b, c = triangles[index]
			divisor = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
			if abs(divisor) < .001:
				continue
			u = ((b[1] - c[1]) * (points[i, 0] - c[0]) + (c[0] - b[0]) * (points[i, 1] - c[1])) / divisor
			v = ((c[1] - a[1]) * (points[i, 0] - c[0]) + (a[0] - c[0]) * (points[i, 1] - c[1])) / divisor
			w = 1 - u - v
			z = u * a[2] + v * b[2] + w * c[2]
			if min(u, v, w) >= -.00001 and low[i] <= z <= high[i]:
				result[i] = True
				break
	return result


def walls(db, assets, statics, ground, low, high, models=None, owners=False, cache=None):
	"""the fixed collision of every solid placed static the runtime does not read as a box, whatever its size, reaching
	into the box, as world triangles held against the ground in pieces no longer than kFloorPiece in plan: (walls, floors).
	walls are the faces steeper than a floor that some ground under them (the terrain or a navmesh) could stand a ride
	below within the band it needs clear, floors the faces a ride stands on that such ground lies within kProbeAbove under.
	road_network.corridor raises each point to the floor a ride stands on there and measures its room to the part of the
	walls in the band over that. with owners, each triangle's index in statics comes after them. cache keeps each model's
	collision on disk"""
	from road_network.corridor import SpatialBins
	from road_network.ground import heights
	models = {} if models is None else models
	read = statics.get('read', np.ones(len(statics['pose']), dtype=bool))
	nav = [m['triangles'] for m in ground['meshes'].values()]
	nav = np.concatenate(nav) if nav else np.empty((0, 3, 3))
	nav = nav[np.all((nav[:, :, :2].max(1) >= low - kFloorPiece) & (nav[:, :, :2].min(1) <= high + kFloorPiece), axis=1)]
	bins = SpatialBins(nav) if len(nav) else None

	def met(points, lo, hi):
		if not len(points):
			return np.zeros(0, dtype=bool)
		terrain = heights(ground['tiles'], points[:, :2])
		if bins is None:
			return (terrain >= lo) & (terrain <= hi)
		return _met(points, terrain, lo, hi, nav, bins.rows(points), bins.offsets, bins.indices)
	found = {False: ([np.empty((0, 3, 3))], [np.empty(0, dtype=int)]), True: ([np.empty((0, 3, 3))], [np.empty(0, dtype=int)])}
	for i in np.flatnonzero(statics['solid'] & ~read):
		pose, scale = statics['pose'][i], statics['scale'][i]
		faces = _model_faces(db, assets, models, statics['base'][i], cache)
		faces = _box_faces(statics['bounds'][i]) if faces is None else faces
		if not len(faces):
			continue
		world = faces @ _rotation(pose[3:]).T * scale + pose[:3]
		world = world[np.all((world[:, :, :2].max(1) >= low) & (world[:, :, :2].min(1) <= high), axis=1)]
		normal = np.cross(world[:, 1] - world[:, 0], world[:, 2] - world[:, 0])
		level = np.abs(normal[:, 2]) >= kFloorNormal * np.maximum(np.linalg.norm(normal, axis=1), 1e-9)
		for floor in (False, True):
			faces = world[level == floor]
			pieces, origin = _split(faces, kFloorPiece)
			if not len(pieces):
				continue
			corners = np.concatenate((pieces, pieces.mean(axis=1, keepdims=True)), axis=1).reshape(-1, 3)
			top, bottom = np.repeat(pieces[:, :, 2].max(1), 4), np.repeat(pieces[:, :, 2].min(1), 4)
			keep = (met(corners, bottom - kProbeAbove, top + kStep) if floor else met(corners, bottom - kHeadroom, top - kStep)).reshape(-1, 4).any(axis=1)
			#a face every piece of which is kept is kept whole
			whole = np.bincount(origin, keep, len(faces)) == np.bincount(origin, minlength=len(faces))
			kept = np.concatenate((faces[whole], pieces[keep & ~whole[origin]]))
			found[floor][0].append(kept)
			found[floor][1].append(np.full(len(kept), i))
	result = tuple(np.concatenate(found[floor][0]) for floor in (False, True))
	return result + tuple(np.concatenate(found[floor][1]) for floor in (False, True)) if owners else result
