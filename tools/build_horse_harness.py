"""Add a cart harness to the HAP horse meshes as a hidden skinned shape.

The straps are grown off the body's bind pose: a breast collar with its neck strap,
traces back to the shaft tugs, a girth band behind the saddle, a back strap with hip
straps down to the breeching, and holdbacks to the shafts. Every strap vertex copies the
skin weights of the nearest body vertex so the harness moves with the coat. The shape is
named TowHitch and hidden, the trailer code shows it when a cart is close or in tow."""
import json
import math
import os
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_alien_craft import Mesh, clone_block, load, make_shape

ROOT = Path(__file__).resolve().parents[1]
HORSE = ROOT / 'mod/meshes/drivables/hap_horse'
WORK = ROOT / 'assets/work/horse_harness'
SOURCE = HORSE / 'horse.nif'
COATS = ('', '_black', '_gray', '_gray2', '_palomino', '_white')
TARGETS = [f'horse{coat}.nif' for coat in COATS] + [f'horse_creature{coat}.nif' for coat in COATS] + [f'horse_creature_ghoul{look}.nif' for look in ('', '2', '3')]
SHAPE = 'TowHitch'
HIDDEN = 1

#straps sit this far off the coat
OFFSET = 2.8
STRAP = 4.0
BAND = 5.5
COLLAR = 6.5
THICK = 0.7
#plain run of the saddle sheet's belt strip, u repeats by reflection along a strap
U0, U1, V0, V1 = 0.15, 0.44, 0.033, 0.076
U_PERIOD = 90.0
EDGE_V = 0.004
#horse frame: the hitch from the profile, the shafts from the cart build sections (cart x, |y|, z)
HITCH_X, HITCH_Z = -10.0, 70.0
COUPLER_X, COUPLER_Z = 189.4, 70.6
SHAFT_SECTIONS = ((250.0, 36.2, 73.85), (149.0, 43.45, 68.75))
LOOP_RADIUS = 5.2
#a strap further than this from the coat belongs to a trunk bone
OFF_BODY = 6.0
TRUNK_BONES = ('Pelvis', 'Spine', 'Spine1', 'Spine2')
GIRTH_X = -22.0
NECK_X = 40.0
COLLAR_Z = 82.0
BREECH_Z = 76.0
HIP_X = -38.0
TUG_X = -24.0
HOLDBACK_X = -48.0
TRACE_HOOK_X = -34.0


def shaft_point(x, side):
	cart_x = COUPLER_X + (x - HITCH_X)
	(x0, y0, z0), (x1, y1, z1) = SHAFT_SECTIONS
	t = (cart_x - x0) / (x1 - x0)
	return np.array((x, side * (y0 + (y1 - y0) * t), z0 + (z1 - z0) * t - (COUPLER_Z - HITCH_Z)))


def bone_transforms(root):
	bones = {}

	def walk(node, parent):
		if not isinstance(node, N.NiNode):
			return
		t = node.get_transform()
		if parent is not None:
			t = t * parent
		bones[node.name.decode()] = (node, t)
		for child in node.children:
			if child:
				walk(child, t)
	walk(root, None)
	return bones


def matrix(t):
	return (np.array([[t.m_11, t.m_12, t.m_13], [t.m_21, t.m_22, t.m_23], [t.m_31, t.m_32, t.m_33]]),
		np.array([t.m_41, t.m_42, t.m_43]))


def bind_pose(shape, bones):
	si = shape.skin_instance
	sd = si.data
	v = np.array([[p.x, p.y, p.z] for p in shape.data.vertices])
	acc = np.zeros_like(v)
	total = np.zeros(len(v))
	names = [b.name.decode() for b in si.bones]
	weights = [[] for _ in v]
	for bi, name in enumerate(names):
		m, tr = matrix(sd.bone_list[bi].get_transform() * sd.get_transform() * bones[name][1])
		for vw in sd.bone_list[bi].vertex_weights:
			acc[vw.index] += (v[vw.index] @ m + tr) * vw.weight
			total[vw.index] += vw.weight
			weights[vw.index].append((name, vw.weight))
	return acc / np.maximum(total, 1e-6)[:, None], weights


class Body:
	def __init__(self, points):
		self.points = points

	def ring(self, centre, axis, angles, offset, slab=3.0, wedge=math.radians(7)):
		centre = np.array(centre, dtype=float)
		e1, e2 = ((np.array((0, 1, 0.)), np.array((0, 0, 1.))) if axis == 0
			else (np.array((1, 0, 0.)), np.array((0, 1, 0.))))
		sel = self.points[np.abs(self.points[:, axis] - centre[axis]) < slab] - centre
		a = np.arctan2(sel @ e2, sel @ e1)
		r = np.hypot(sel @ e1, sel @ e2)
		radii = []
		for ang in angles:
			d = np.abs((a - ang + math.pi) % (2 * math.pi) - math.pi)
			hit = r[d < wedge]
			radii.append(hit.max() if len(hit) else np.nan)
		radii = np.array(radii)
		if np.isnan(radii).any():
			idx = np.arange(len(radii))
			radii = np.interp(idx, idx[~np.isnan(radii)], radii[~np.isnan(radii)])
		smooth = radii.copy()
		for i in range(1, len(radii) - 1):
			smooth[i] = (radii[i - 1] + radii[i] + radii[i + 1]) / 3
		points, normals = [], []
		for ang, rr in zip(angles, smooth):
			direction = math.cos(ang) * e1 + math.sin(ang) * e2
			points.append(centre + direction * (rr + offset))
			normals.append(direction)
		return np.array(points), np.array(normals)

	def top(self, x, offset, slab=2.5):
		sel = self.points[(np.abs(self.points[:, 0] - x) < slab) & (np.abs(self.points[:, 1]) < 6)]
		return sel[:, 2].max() + offset


def unit(v):
	return v / max(np.linalg.norm(v), 1e-9)


class Builder:
	def __init__(self):
		self.positions, self.normals, self.uvs, self.tris = [], [], [], []

	def ribbon(self, points, normals, width, thick, closed=False):
		n = len(points)
		points = np.array(points, dtype=float)
		normals = np.array([unit(v) for v in normals])
		tangents = []
		for i in range(n):
			before = points[i - 1] if (closed or i > 0) else points[i]
			after = points[(i + 1) % n] if (closed or i < n - 1) else points[i]
			tangents.append(unit(after - before))
		sides, ups = [], []
		for t, nm in zip(tangents, normals):
			side = unit(np.cross(nm, t))
			up = unit(np.cross(t, side))
			sides.append(side)
			ups.append(up)
		arc = [0.0]
		for i in range(1, n):
			arc.append(arc[-1] + np.linalg.norm(points[i] - points[i - 1]))
		if closed:
			arc.append(arc[-1] + np.linalg.norm(points[0] - points[-1]))
		faces = (
			(lambda i: (ups[i], sides[i], 1, 1), (V0, V1)),
			(lambda i: (-ups[i], -sides[i], 1, 1), (V0, V1)),
			(lambda i: (sides[i], ups[i], 1, 1), (V0, V0 + EDGE_V)),
			(lambda i: (-sides[i], -ups[i], 1, 1), (V0, V0 + EDGE_V)),
		)
		for face, (va, vb) in faces:
			base = len(self.positions)
			count = n + (1 if closed else 0)
			for k in range(count):
				i = k % n
				normal, across, _, _ = face(i)
				half_w = width / 2 if np.allclose(np.abs(normal @ ups[i]), 1, atol=1e-3) else thick / 2
				half_t = thick / 2 if half_w == width / 2 else width / 2
				centre = points[i] + normal * half_t
				phase = (arc[k] % (2 * U_PERIOD)) / U_PERIOD
				u = U0 + (U1 - U0) * (phase if phase <= 1 else 2 - phase)
				for s, vv in ((-1, va), (1, vb)):
					self.positions.append(centre + across * half_w * s)
					self.normals.append(normal)
					self.uvs.append((u, vv))
			for k in range(count - 1):
				a, b = base + 2 * k, base + 2 * k + 1
				c, d = base + 2 * (k + 1), base + 2 * (k + 1) + 1
				normal = self.normals[a]
				for tri in ((a, b, d), (a, d, c)):
					p0, p1, p2 = (self.positions[j] for j in tri)
					if np.cross(p1 - p0, p2 - p0) @ normal < 0:
						tri = (tri[0], tri[2], tri[1])
					self.tris.append(tri)

	def loop(self, centre, radius, width, thick, axis=0, segments=24):
		angles = np.linspace(0, 2 * math.pi, segments, endpoint=False)
		e1, e2 = ((np.array((0, 1, 0.)), np.array((0, 0, 1.))) if axis == 0
			else (np.array((1, 0, 0.)), np.array((0, 0, 1.))))
		points = [np.array(centre) + (math.cos(a) * e1 + math.sin(a) * e2) * radius for a in angles]
		normals = [math.cos(a) * e1 + math.sin(a) * e2 for a in angles]
		self.ribbon(points, normals, width, thick, closed=True)


def curve(a, b, sag, count=12):
	a, b = np.array(a, dtype=float), np.array(b, dtype=float)
	points = []
	for t in np.linspace(0, 1, count):
		p = a + (b - a) * t
		p[2] -= sag * math.sin(math.pi * t)
		points.append(p)
	return points


def outward(points, side):
	#a strap running along the flank lies flat against it, one reaching out sideways lies flat upward
	run = np.array(points[-1]) - np.array(points[0])
	flat = np.array((0, 0, 1.)) if abs(run[1]) > abs(run[0]) else np.array((0, side, 0.))
	return [flat for _ in points]


def design(body):
	build = Builder()
	#girth band behind the saddle cantle, a full ring
	angles = np.linspace(0, 2 * math.pi, 56, endpoint=False)
	pts, nms = body.ring((GIRTH_X, 0, 85), 0, angles, OFFSET)
	build.ribbon(pts, nms, BAND, THICK, closed=True)
	#breast collar across the chest, from shoulder to shoulder
	angles = np.linspace(math.radians(100), math.radians(-100), 40)
	collar, cn = body.ring((NECK_X - 2, 0, COLLAR_Z), 2, angles, OFFSET)
	build.ribbon(collar, cn, COLLAR, THICK)
	#neck strap over the withers joining the collar ends
	angles = np.linspace(math.radians(-16), math.radians(196), 36)
	neck, nn = body.ring((NECK_X, 0, 86), 0, angles, OFFSET)
	build.ribbon(neck, nn, STRAP, THICK)
	#back strap along the spine from the girth to the croup
	spine = []
	for x in np.linspace(GIRTH_X, -44, 12):
		spine.append(np.array((x, 0, body.top(x, OFFSET))))
	build.ribbon(spine, [np.array((0, 0, 1.))] * len(spine), STRAP, THICK)
	#breeching across the buttocks
	angles = np.linspace(math.radians(80), math.radians(280), 44)
	breech, bn = body.ring((HIP_X, 0, BREECH_Z), 2, angles, OFFSET)
	build.ribbon(breech, bn, BAND, THICK)
	for side in (1, -1):
		#hip strap from the back strap down to the breeching
		angles = np.linspace(math.radians(90), math.radians(90 - side * 118), 20) if side > 0 \
			else np.linspace(math.radians(90), math.radians(90 + 118), 20)
		hip, hn = body.ring((HIP_X, 0, 86), 0, angles, OFFSET)
		build.ribbon(hip, hn, STRAP, THICK)
		#tug hanging from the girth to the shaft loop, the loops themselves are cart geometry
		girth_side, _ = body.ring((GIRTH_X, 0, 85), 0, [math.radians(90 - side * 100)] if side > 0 else [math.radians(90 + 100)], OFFSET)
		shaft = shaft_point(TUG_X, side)
		start = girth_side[0].copy()
		start[0] = TUG_X
		tug = curve(start, shaft + np.array((0, 0, LOOP_RADIUS + 1)), 0.0, 8)
		build.ribbon(tug, outward(tug, side), STRAP, THICK)
		#trace from the collar end back along the flank to the hook on the shaft
		collar_end = collar[0] if side > 0 else collar[-1]
		hook = shaft_point(TRACE_HOOK_X, side) + np.array((0, side * 1.5, 0))
		trace = curve(collar_end + np.array((-2, side * 1.0, -1)), hook, 2.5, 16)
		build.ribbon(trace, outward(trace, side), STRAP, THICK)
		#holdback from the breeching end to the shaft behind the hip
		breech_end = breech[0] if side > 0 else breech[-1]
		hold_shaft = shaft_point(HOLDBACK_X, side)
		hold = curve(breech_end + np.array((0, side * 0.5, 0)), hold_shaft + np.array((2, 0, LOOP_RADIUS + 1)), 1.0, 10)
		build.ribbon(hold, outward(hold, side), STRAP, THICK)
	return build


def skin_weights(positions, body_points, body_weights, trunk):
	#a strap on the coat moves with the coat, a strap reaching out to the shafts is rigid
	#to the nearest trunk bone so a leg swing never carries a loop away
	out = []
	for chunk in range(0, len(positions), 512):
		block = np.array(positions[chunk:chunk + 512])
		d = ((block[:, None, :] - body_points[None, :, :]) ** 2).sum(axis=2)
		for point, row, best in zip(block, d.argmin(axis=1), d.min(axis=1)):
			if best <= OFF_BODY * OFF_BODY:
				out.append(body_weights[row])
				continue
			name = min(trunk, key=lambda item: abs(item[1] - point[0]))[0]
			out.append([(name, 1.0)])
	return out


def preview(body_points, saddle_points, build, path):
	import matplotlib
	matplotlib.use('Agg')
	import matplotlib.pyplot as plt
	pos = np.array(build.positions)
	fig, axes = plt.subplots(1, 3, figsize=(24, 8))
	for ax, (i, j, title) in zip(axes, ((0, 2, 'side'), (0, 1, 'top'), (1, 2, 'rear'))):
		ax.scatter(body_points[:, i], body_points[:, j], s=1, c='#bbbbbb')
		ax.scatter(saddle_points[:, i], saddle_points[:, j], s=1, c='#88aacc')
		ax.scatter(pos[:, i], pos[:, j], s=1, c='#7a3b14')
		ax.set_aspect('equal')
		ax.set_title(title)
	fig.savefig(path, dpi=80)


def heading(bones):
	#the rest frame differs between coats, the source export faces +x and the game coats face +y
	def position(name):
		return matrix(bones[name if name in bones else 'Bip01 ' + name][1])[1]
	forward = position('Neck') - position('Pelvis')
	return math.atan2(forward[1], forward[0])


def yawed(points, angle):
	c, s = math.cos(angle), math.sin(angle)
	points = np.array(points, dtype=float)
	return np.column_stack((points[:, 0] * c - points[:, 1] * s, points[:, 0] * s + points[:, 1] * c, points[:, 2]))


def inject(path, build, weights, shader_source, source_heading, label=SHAPE):
	data = load(path)
	root = data.roots[0]
	for child in list(root.children):
		if child and child.name == label.encode():
			root.remove_child(child)
	bones = bone_transforms(root)
	turn = heading(bones) - source_heading
	saddle = next(s for s in root.tree() if isinstance(s, N.NiTriBasedGeom) and s.name == b'Saddle')
	props = []
	for source in saddle.properties:
		prop = clone_block(source)
		if isinstance(prop, N.BSShaderPPLightingProperty):
			prop.texture_set = clone_block(prop.texture_set)
		props.append(prop)
	positions = yawed(build.positions, turn)
	mesh = Mesh(label, positions, yawed(build.normals, turn), np.ones((len(positions), 4)),
		np.array(build.uvs), np.array(build.tris), props)
	shape = make_shape(label, mesh)
	shape.flags = 14 | HIDDEN
	#the coat variants carry the Bip01 prefix on their bone nodes, the source export does not
	def resolve(name):
		for key in (name, 'Bip01 ' + name, name.replace('Bip01 ', '')):
			if key in bones:
				return key
		raise KeyError(name)
	used = []
	for entry in weights:
		for name, _ in entry:
			if resolve(name) not in used:
				used.append(resolve(name))
	si = N.BSDismemberSkinInstance()
	si.skeleton_root = root
	si.num_bones = len(used)
	si.bones.update_size()
	sd = N.NiSkinData()
	sd.has_vertex_weights = 1
	sd.num_bones = len(used)
	sd.bone_list.update_size()
	for bi, name in enumerate(used):
		node, world = bones[name]
		si.bones[bi] = node
		entry = sd.bone_list[bi]
		entry.set_transform(world.get_inverse())
		rows = [(vi, w) for vi, vertex in enumerate(weights) for n, w in vertex if resolve(n) == name]
		entry.num_vertices = len(rows)
		entry.vertex_weights.update_size()
		for slot, (vi, w) in zip(entry.vertex_weights, rows):
			slot.index, slot.weight = vi, float(w)
	si.data = sd
	shape.skin_instance = si
	root.add_child(shape)
	shape.update_skin_partition(maxbonesperpartition=18, maxbonespervertex=4, stripify=False,
		trianglepartmap=[0] * len(build.tris), maximize_bone_sharing=True)
	for part in si.partitions:
		part.part_flag.pf_editor_visible = 1
		part.part_flag.pf_start_net_boneset = 1
	shape.update_skin_center_radius()
	with Path(path).open('wb') as stream:
		data.write(stream)
	return dict(file=str(Path(path).relative_to(ROOT)), turn=round(math.degrees(turn), 1), bones=used, partitions=si.num_partitions,
		blocks=si.skin_partition.num_skin_partition_blocks)


def main():
	source = load(SOURCE)
	root = source.roots[0]
	bones = bone_transforms(root)
	shapes = {s.name.decode(): s for s in root.tree() if isinstance(s, N.NiTriBasedGeom)}
	body_points, body_weights = bind_pose(shapes['Horse Body'], bones)
	saddle_points, _ = bind_pose(shapes['Saddle'], bones)
	build = design(Body(body_points))
	trunk = [(name, matrix(bones[name][1])[1][0]) for name in TRUNK_BONES]
	weights = skin_weights(build.positions, body_points, body_weights, trunk)
	WORK.mkdir(parents=True, exist_ok=True)
	preview(body_points, saddle_points, build, WORK / 'harness_preview.png')
	report = dict(vertices=len(build.positions), triangles=len(build.tris), files=[])
	for name in TARGETS:
		report['files'].append(inject(HORSE / name, build, weights, shapes['Saddle'], heading(bones)))
	(WORK / 'build_report.json').write_text(json.dumps(report, indent=2) + '\n')
	print(json.dumps({k: v for k, v in report.items() if k != 'files'}), [f['file'] for f in report['files']])
	print('bones', report['files'][0]['bones'], 'partitions', report['files'][0]['partitions'])


if __name__ == '__main__':
	main()
