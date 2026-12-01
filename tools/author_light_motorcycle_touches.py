"""Author the light bikes' hot pipe shells, peg scrape rigs and roost emitters, no backfire outlets."""
import argparse
import io
import os
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from scipy.spatial import ConvexHull
from pyffi.formats.nif import NifFormat as N
from build_vertibird_onebody import load, find, make_node
from build_small_plane_effects import system, node, BSA
from author_motorcycle_drama import tune
from author_hotrod_exhaust import make_anchor
from author_motorcycle_contact import MARKER
from bsa_archive import BSAReader

ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / 'mod/meshes/drivables'
DEPLOY = Path('/mnt/d/Modding/VNV/mods/New Vegas Drivables/meshes/drivables')
SHELL_OFFSET = .25
PIPE_SHELL = 'DrvExhaustPipe'
ROOST = 'DrvRoost'
CLODS = 'DrvRoostClods'
DUST = 'DrvRoostDust'
GRAVITY = 900.0
#per bike: body shape, component picker (bbox lo, hi in root space), header cut (x above), bone name or None
PIPES = {
	'scrambler': [dict(shape='scrambler_Body_0', bone='DrvSuspensionFrame', side=-1,
		pick=lambda lo, hi: lo[0] < -60 and hi[1] < 0 and lo[1] < -8, cut=-20)],
	'shuriken': [dict(shape='shuriken_Body_5', bone=None, side=side,
		pick=lambda lo, hi, side=side: lo[0] < -25 and hi[0] > 15 and 7 < min(lo[1] * side, hi[1] * side) < 10
			and max(lo[1] * side, hi[1] * side) > 12 and hi[2] > 45 and lo[2] < 32, cut=-12) for side in (-1, 1)],
}
#scrape hulls take the low outer metal, pegs and cases, in root space
METAL = {'scrambler': dict(below=30, beyond=7), 'shuriken': dict(below=32, beyond=7)}


def material_index(shape):
	return int(shape.name.decode().rsplit('_', 1)[1])


def properties(name, index):
	shader = N.BSShaderPPLightingProperty()
	shader.shader_type = N.BSShaderType.SHADERDEFAULT
	shader.shader_flags.sf_specular = True
	shader.shader_flags.sf_remappable_textures = True
	shader.shader_flags.sf_z_buffer_test = True
	shader.shader_flags_2.sf_2_z_buffer_write = True
	shader.texture_set = N.BSShaderTextureSet()
	shader.texture_set.num_textures = 6
	shader.texture_set.textures.update_size()
	for slot, suffix in enumerate(('d', 'n')):
		shader.texture_set.textures[slot] = f'textures\\drivables\\{name}\\{name}_{index}_{suffix}.dds'.encode()
	material = N.NiMaterialProperty()
	material.ambient_color.r = material.ambient_color.g = material.ambient_color.b = 1
	material.diffuse_color.r = material.diffuse_color.g = material.diffuse_color.b = 1
	material.specular_color.r = material.specular_color.g = material.specular_color.b = .25
	material.glossiness = 18
	material.alpha = 1
	return [material, shader]


def components(shape):
	triangles = np.array(shape.data.get_triangles())
	parent = list(range(shape.data.num_vertices))

	def root_of(a):
		while parent[a] != a:
			parent[a] = parent[parent[a]]
			a = parent[a]
		return a
	for a, b, c in triangles:
		for x, y in ((a, b), (b, c)):
			ra, rb = root_of(x), root_of(y)
			if ra != rb:
				parent[ra] = rb
	groups = {}
	for i in range(len(parent)):
		groups.setdefault(root_of(i), []).append(i)
	return [np.array(g) for g in groups.values()], triangles


def transform(node, root):
	return np.array(node.get_transform(root).as_list())


def root_points(shape, root):
	vertices = shape.get_skin_deformation()[0] if shape.skin_instance else shape.data.vertices
	return (np.array([v.as_list() + [1] for v in vertices]) @ transform(shape, root))[:, :3]


def root_normals(shape, root):
	basis = transform(shape, root)[:3, :3]
	normals = np.array([n.as_list() for n in shape.data.normals]) @ basis
	return normals / np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-6)


def shape_parent(root, shape):
	return next(p for p in root.tree() if isinstance(p, N.NiNode) and any(c is shape for c in p.children))


def remove_named(root, prefixes):
	for parent in list(root.tree()):
		if not isinstance(parent, N.NiNode):
			continue
		for child in list(parent.children):
			if child and child.name.startswith(prefixes):
				parent.remove_child(child)


def pipe_bone(shape, bone):
	if bone is None:
		return None
	skin = shape.skin_instance
	return next(b for b in skin.bones if b.name == bone.encode())


def shell(name, root, spec, index):
	shape = find(root, spec['shape'])
	groups, triangles = components(shape)
	points, normals = root_points(shape, root), root_normals(shape, root)
	chosen = [g for g in groups if len(g) >= 40 and spec['pick'](points[g].min(0), points[g].max(0))]
	assert len(chosen) == 1, (name, spec['shape'], [len(g) for g in chosen])
	member = np.zeros(len(points), bool)
	member[chosen[0]] = True
	centre = points[triangles].mean(1)
	keep = member[triangles].all(1) & (centre[:, 0] > spec['cut'])
	faces = triangles[keep]
	used = np.unique(faces)
	remap = {old: new for new, old in enumerate(used)}
	parent = pipe_bone(shape, spec['bone']) or find(root, 'Body')
	into = np.linalg.inv(transform(parent, root))
	local = (np.c_[points[used] + normals[used] * SHELL_OFFSET, np.ones(len(used))] @ into)[:, :3]
	local_normals = normals[used] @ into[:3, :3]
	uv = np.array([shape.data.uv_sets[0][i].as_list() for i in used])
	out = N.NiTriShape()
	out.name = f'{PIPE_SHELL}{index:02d}'.encode()
	out.flags = 14
	out.scale = 1
	out.rotation.set_identity()
	out.set_properties(properties(name, material_index(shape)))
	out.data = N.NiTriShapeData()
	out.data.num_vertices = len(used)
	out.data.has_vertices = out.data.has_normals = True
	out.data.vertices.update_size()
	out.data.normals.update_size()
	out.data.num_uv_sets = 1
	out.data.uv_sets.update_size()
	out.data.set_triangles([[remap[v] for v in face] for face in faces])
	for dst, src in zip(out.data.vertices, local):
		dst.x, dst.y, dst.z = map(float, src)
	for dst, src in zip(out.data.normals, local_normals):
		dst.x, dst.y, dst.z = map(float, src)
	for dst, src in zip(out.data.uv_sets[0], uv):
		dst.u, dst.v = map(float, src)
	out.data.update_center_radius()
	out.update_tangent_space()
	parent.add_child(out)
	return len(used), len(faces), points[used].min(0).round(1).tolist(), points[used].max(0).round(1).tolist()


def metal(name, root, side):
	spec = METAL[name]
	rows = []
	for shape in root.tree():
		if isinstance(shape, N.NiTriShape) and shape.name.startswith(f'{name}_Body_'.encode()):
			rows.append(root_points(shape, root))
	points = np.concatenate(rows)
	mask = (points[:, 2] < spec['below']) & (points[:, 1] * side > spec['beyond'])
	return points[mask]


def body_local(root, points):
	into = np.linalg.inv(transform(find(root, 'Body'), root))
	return (np.c_[points, np.ones(len(points))] @ into)[:, :3]


def drama(name, root):
	body = find(root, 'Body')
	archive = BSAReader(BSA)
	sparks = archive.extract(r'meshes\effects\trapcomputersparksfx.nif')
	report = {}
	for i, side in enumerate(('L', 'R')):
		contact = node('DrvScrapeMetal' + side)
		vertices = body_local(root, metal(name, root, -1 if i == 0 else 1))
		hull = vertices[ConvexHull(vertices).vertices]
		marker = node(MARKER.decode())
		extra = N.NiFloatsExtraData()
		extra.name = b'MetalHullXYZ'
		extra.num_floats = hull.size
		extra.data.update_size()
		for j, value in enumerate(hull.ravel()):
			extra.data[j] = float(value)
		marker.add_extra_data(extra)
		contact.add_child(marker)
		body.add_child(contact)
		source = node('DrvScrapeSource' + side)
		source.rotation.m_11, source.rotation.m_13 = .6, .8
		source.rotation.m_31, source.rotation.m_33 = -.8, .6
		spark = system(sparks, b'pShocks01', 'MotorcycleSparks' + side, source, True)
		tune(spark, 48, 260, 2, .24, (1, .6, .12))
		body.add_child(source)
		report[side] = dict(hull=len(hull))
	return report


def gravity(obj, anchor):
	modifier = N.NiPSysGravityModifier()
	modifier.name = b'DrvRoostGravity'
	modifier.target = obj
	modifier.active = True
	modifier.gravity_object = anchor
	modifier.gravity_axis.x = modifier.gravity_axis.y = 0
	modifier.gravity_axis.z = -1
	modifier.strength = GRAVITY
	modifier.force_type = 0
	kept = list(obj.modifiers)
	position = next(i for i, m in enumerate(kept) if isinstance(m, N.NiPSysPositionModifier))
	kept.insert(position, modifier)
	obj.num_modifiers = len(kept)
	obj.modifiers.update_size()
	for i, m in enumerate(kept):
		m.order = i
		obj.modifiers[i] = m


def roost(name, root, rear_centre, radius):
	body = find(root, 'Body')
	archive = BSAReader(BSA)
	debris = archive.extract(r'meshes\effects\impactexplosiondirt.nif')
	wisps = archive.extract(r'meshes\vehicles\vertibirdencount01.nif')
	anchor = node(ROOST)
	anchor.translation.x = rear_centre[0] - 8
	anchor.translation.y = rear_centre[1]
	anchor.translation.z = rear_centre[2] - radius + 2
	#local z throws rearward and up in body space
	anchor.rotation.m_11, anchor.rotation.m_13 = .53, .85
	anchor.rotation.m_31, anchor.rotation.m_33 = -.85, .53
	clods = system(debris, b'pSmallDebrisFlying', CLODS, anchor, True)
	tune(clods, 96, 330, 2.4, .85, (.50, .42, .33))
	emitter, = [m for m in clods.modifiers if isinstance(m, N.NiPSysEmitter)]
	emitter.width = emitter.height = 8
	emitter.depth = 3
	emitter.speed_variation = 120
	emitter.declination, emitter.declination_variation = .15, .35
	emitter.radius_variation = 1.2
	for m in clods.modifiers:
		if isinstance(m, N.NiPSysGrowFadeModifier):
			m.grow_time, m.fade_time, m.base_scale = .02, .25, 1
		if isinstance(m, N.NiPSysRotationModifier):
			m.initial_rotation_speed, m.initial_rotation_speed_variation = 6, 4
			m.random_initial_axis = True
		if isinstance(m, N.BSPSysSimpleColorModifier):
			m.fade_in_percent, m.fade_out_percent = .02, .7
			for i, c in enumerate(m.colors):
				c.a = 1 if i < 2 else 0
	gravity(clods, root)
	dust = system(wisps, b'pTornadoWisps', DUST, anchor, True)
	tune(dust, 64, 150, 16, 1.0, (.55, .45, .33))
	emitter, = [m for m in dust.modifiers if isinstance(m, N.NiPSysEmitter)]
	emitter.width = emitter.height = 10
	emitter.depth = 3
	emitter.speed_variation = 70
	emitter.declination, emitter.declination_variation = .35, .45
	emitter.radius_variation = 8
	for m in dust.modifiers:
		if isinstance(m, N.NiPSysGrowFadeModifier):
			m.grow_time, m.fade_time, m.base_scale = .15, .5, .6
		if isinstance(m, N.BSPSysSimpleColorModifier):
			m.fade_in_percent, m.fade_out_percent = .05, .5
			for i, c in enumerate(m.colors):
				c.a = .55 if i < 2 else 0
	body.add_child(anchor)


def rear_wheel(root, name):
	wheel = find(root, 'WheelRL')
	centre = transform(wheel, root)[3, :3]
	tyre = next(s for s in wheel.tree() if isinstance(s, N.NiTriShape)
		and s.name == f'{name}_WheelRL_{6 if name == "shuriken" else 0}'.encode())
	points = root_points(tyre, root)
	radius = float(np.max(np.linalg.norm((points - centre)[:, [0, 2]], axis=1)))
	return centre, radius


def author(name, root):
	remove_named(root, (PIPE_SHELL.encode(), b'DrvBackfire', b'DrvScrape', ROOST.encode()))
	report = {'shells': [shell(name, root, spec, i + 1) for i, spec in enumerate(PIPES[name])]}
	report['drama'] = drama(name, root)
	centre, radius = rear_wheel(root, name)
	roost(name, root, centre, radius)
	report['roost'] = dict(centre=centre.round(2).tolist(), radius=round(radius, 2))
	return report


def validate(name, root):
	shells = [s for s in root.tree() if isinstance(s, N.NiTriShape) and s.name.startswith(PIPE_SHELL.encode())]
	assert len(shells) == len(PIPES[name]), name
	for s in shells:
		shader, = [p for p in s.properties if isinstance(p, N.BSShaderPPLightingProperty)]
		material, = [p for p in s.properties if isinstance(p, N.NiMaterialProperty)]
		assert shader.shader_type == N.BSShaderType.SHADERDEFAULT and material.alpha == 1
		assert s.data.num_triangles >= 8 and not s.skin_instance
	for s in root.tree():
		if isinstance(s, N.NiTriShape) and s.name.startswith(name.encode() + b'_'):
			own, = [p for p in s.properties if isinstance(p, N.BSShaderPPLightingProperty)]
			for other in shells:
				assert own not in other.properties, (s.name, 'shared shader property')
	for side in 'LR':
		marker = find(find(root, 'DrvScrapeMetal' + side), MARKER.decode())
		extra, = marker.get_extra_datas()
		hull = np.array(list(extra.data)).reshape(-1, 3)
		assert 4 <= len(hull) <= 1024 and np.isfinite(hull).all(), (name, side)
		assert (hull[:, 1] * (1 if side == 'R' else -1)).min() > 0, (name, side, 'hull crosses the centre line')
		sparks = find(root, 'MotorcycleSparks' + side)
		assert sparks.controller.interpolator.float_value == 0 and sparks.controller.interpolator.data is None
	for psys in (CLODS, DUST):
		obj = find(root, psys)
		assert obj.controller.target is obj and obj.controller.interpolator.data is None
		assert obj.controller.interpolator.float_value == 0 and obj.world_space
		emitter, = [m for m in obj.modifiers if isinstance(m, N.NiPSysEmitter)]
		basis = np.array(emitter.emitter_object.get_transform(root).as_list())
		thrown = np.array([0, 0, 1, 0]) @ basis
		assert thrown[0] < -.7 and thrown[2] > .3, (psys, thrown)
	clods = find(root, CLODS)
	assert any(isinstance(m, N.NiPSysGravityModifier) for m in clods.modifiers)
	assert [m.order for m in clods.modifiers] == list(range(len(clods.modifiers)))


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument('--check', action='store_true')
	parser.add_argument('--deploy', action='store_true')
	args = parser.parse_args()
	for name in ('shuriken', 'scrambler'):
		path = MESHES / name / f'{name}_onebody.nif'
		if not args.check:
			data = load(path)
			report = author(name, data.roots[0])
			with path.open('wb') as f:
				data.write(f)
			print(name, report)
		validate(name, load(path).roots[0])
		if args.deploy and not args.check:
			target = DEPLOY / name / path.name
			target.write_bytes(path.read_bytes())
			print('deployed', target)
	print('PASS light motorcycle touches: pipe shells, scrape rigs, roost emitters, no backfires')


if __name__ == '__main__':
	main()
