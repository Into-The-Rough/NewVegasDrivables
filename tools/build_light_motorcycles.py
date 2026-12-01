"""Build Shuriken and Scrambler assets through the fleet's rigid NIF primitives."""
import json
import os
import subprocess
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from PIL import Image, ImageChops, ImageOps
from scipy.spatial import ConvexHull
from pyffi.formats.nif import NifFormat as N
from build_phys_proxy import convex_shape
from build_vertibird_onebody import load, find, make_node
from build_fleet_punctures import selected
from build_truck_puncture import rig_wheel
from fit_cycle_collision import fit as fit_cycle_collision
from normalize_motorcycle_rig import normalize as normalize_motorcycle_rig

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/new_bikes'
TEXCONV = ROOT.parent / 'concrete-barriers-fnv/tools/vendor/texconv.exe'
SPECS = {
	'shuriken': dict(mass=156, pelvis=[-29, 0, 68], grip=[19.5, 20.5, 74], foot=[-19.5, 16, 28],
		steer=[26, 0, 67], lamp=[38.75, 0, 62.54], exhaust=[[-65, -19, 43], [-65, 19, 43]]),
	'scrambler': dict(mass=186, pelvis=[-22, 0, 58], grip=[14.5, 21, 71], foot=[-9, 12, 14],
		steer=[27, 0, 61], lamp=[34, 0, 65], exhaust=[[-69, -11, 31]]),
}
SHURIKEN_TEXTURES = (
	('Shared/back_light_BC.png', None, None, None),
	('Shared/lamp_glass_BC.png', 'Shared/lamp_glass_N.jpg', 'Shared/lamp_glass_AO.png', None),
	('Shared/lamp_BC.png', 'Shared/lamp_N.png', 'Shared/lamp_AO.png', None),
	('Shared/lamp_inside_BC.png', 'Shared/lamp_inside_N.png', 'Shared/lamp_inside_AO.png', 'Shared/lamp_inside_S.png'),
	('Tints/chinese_red.png', None, None, None),
	('shuriken_engine_BC.png', 'Shuriken_engine_body_N.png', 'shuriken_engine_body_AO.png', 'shuriken_engine_body_S.jpg'),
	('shuriken_tirel_BC.png', 'Shuriken_tire_N.png', 'shuriken_tirel_AO.png', 'shuriken_tirel_S.png'),
	('shuriken_wheel_BC.png', 'Shuriken_Wheel_N.png', 'shuriken_wheel_AO.png', 'shuriken_wheel_S.png'),
	('shuriken_shock_BC.png', 'Shuriken_shock_N.png', 'shuriken_shock_AO.png', 'shuriken_shock_S.png'),
)


def win(path):
	return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()


def textures(name):
	work = WORK / name
	out = ROOT / 'mod/textures/drivables' / name
	out.mkdir(parents=True, exist_ok=True)
	prepared = work / 'prepared'
	prepared.mkdir(exist_ok=True)
	source = work / 'source/3 Shuriken/Texture' if name == 'shuriken' else work / 'textures'
	maps = SHURIKEN_TEXTURES if name == 'shuriken' else (
		('1001_albedo.jpg', '1001_normal.png', '1001_AO.jpg', '1001_roughness.jpg'),)
	for index, (diffuse, normal, ao, spec) in enumerate(maps):
		paint = ROOT / 'assets/source/shuriken-wasteland/body.png' if name == 'shuriken' and index == 4 else source / diffuse
		color = Image.open(paint).convert('RGB')
		if name == 'shuriken' and index == 4:
			color = color.resize((1024, 1024), Image.Resampling.LANCZOS)
		color.thumbnail((2048, 2048), Image.Resampling.LANCZOS)
		if ao:
			occlusion = Image.open(source / ao).convert('RGB').resize(color.size, Image.Resampling.LANCZOS)
			color = ImageChops.multiply(color, Image.blend(Image.new('RGB', color.size, 'white'), occlusion, .6))
		normals = Image.open(source / normal).convert('RGB').resize(color.size, Image.Resampling.LANCZOS) if normal else Image.new('RGB', color.size, (128, 128, 255))
		mask = Image.open(source / spec).convert('L').resize(color.size, Image.Resampling.LANCZOS) if spec else Image.new('L', color.size, 24)
		if name == 'scrambler':
			mask = ImageOps.invert(mask)
		mask = mask.point(lambda v: int(v * .45))
		normals.putalpha(mask)
		for suffix, image, fmt in (('d', color, 'BC1_UNORM'), ('n', normals, 'BC3_UNORM')):
			path = prepared / f'{name}_{index}_{suffix}.png'
			image.save(path)
			subprocess.run([str(TEXCONV), '-nologo', '-y', '-dx9', '-m', '0', '-f', fmt,
				'-sepalpha', '-o', win(out), win(path)], check=True, stdout=subprocess.DEVNULL)
	return len(maps)


def properties(name, index):
	shader = N.BSShaderPPLightingProperty()
	#pyffi defaults to the grass shader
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


def contact(wheel, points):
	marker = make_node('DrvMotorcycleContact', (0, 0, 0))
	hull = points[ConvexHull(points).vertices]
	assert len(hull) <= 1024
	extra = N.NiFloatsExtraData()
	extra.name = b'TyreHullXYZ'
	extra.num_floats = hull.size
	extra.data.update_size()
	for i, value in enumerate(hull.ravel()):
		extra.data[i] = float(value)
	marker.add_extra_data(extra)
	wheel.add_child(marker)


def effects(name, joint, spec, wheels):
	from add_vehicle_headlights import fresh_donor
	from add_vehicle_headlamp_lenses import build_disc, build_glow_disc, fresh_dead_props
	from author_hotrod_exhaust import make_anchor, clone_heat
	from add_tire_fx_nodes import make_value_node
	lamp = make_node('HeadlightL', np.array(spec['lamp']) - spec['steer'])
	cone = fresh_donor()
	cone.name = b'HeadlightConeL'
	cone.flags |= 1
	cone.rotation.set_identity()
	cone.translation.x = cone.translation.y = cone.translation.z = 0
	cone.scale = .6
	lamp.add_child(cone)
	glow = find(load(ROOT / 'mod/meshes/drivables/motorcycle/motorcycle_onebody.nif').roots[0], 'HeadlampGlowL')
	for label, mesh, props in (('Dead', build_disc, fresh_dead_props()), ('Glow', build_glow_disc, list(glow.properties))):
		shape = N.NiTriShape()
		shape.name = ('Headlamp' + label + 'L').encode()
		shape.flags = 15
		shape.rotation.set_identity()
		shape.scale = 1
		shape.translation.x = .12
		shape.data = mesh(4.2)
		shape.set_properties(props)
		if name == 'shuriken':
			#the enduro has two tilted lens faces; keep their source shape instead of a floating disc
			source = find(joint['SteerFL'], 'shuriken_SteerFL_1')
			shape.data = N.NiTriShapeData()
			shape.data.deepcopy(source.data)
			shape.set_properties(properties(name, 1))
			material = next(p for p in shape.properties if isinstance(p, N.NiMaterialProperty))
			if label == 'Glow':
				material.emissive_color.r = material.emissive_color.g = material.emissive_color.b = 1
			else:
				material.diffuse_color.r = material.diffuse_color.g = material.diffuse_color.b = .08
			joint['SteerFL'].add_child(shape)
		else:
			lamp.add_child(shape)
	joint['SteerFL'].add_child(lamp)
	for key in ('WheelFL', 'WheelRL'):
		position = np.array(wheels[key]['centre'])
		position[2] -= wheels[key]['radius']
		parent = joint['SteerFL'] if key == 'WheelFL' else joint['Body']
		if key == 'WheelFL':
			position -= spec['steer']
		parent.add_child(make_value_node('TireSmoke' + key[-2:], position, 24))
	for index, position in enumerate(spec['exhaust'], 1):
		anchor = make_anchor(index, position)
		anchor.add_child(clone_heat(ROOT / 'mod/meshes/drivables/hoverbike/hoverbike_onebody.nif', index))
		anchor.add_child(make_value_node('TireSmokeFR' if index == 1 else 'TireSmokeRR', (0, 0, 0), 24))
		joint['Body'].add_child(anchor)


def build(name):
	spec = SPECS[name]
	report = json.loads((WORK / name / 'geometry.json').read_text())
	data = load(ROOT / 'mod/meshes/drivables/motorcycle/motorcycle_onebody.nif')
	root = data.roots[0]
	root.name = name.encode()
	rot = find(root, 'RotControl')
	rot.set_children([])
	root.controller = None
	for n in root.tree():
		if isinstance(n, N.NiAVObject):
			n.controller = None
	joint = {}
	pivots = {'Body': [0, 0, 0], 'SteerFL': spec['steer']}
	for key in ('WheelFL', 'WheelRL'):
		pivots[key] = report['wheels'][key]['centre']
	pivots['DrvMotorcycleMudguard'] = pivots['WheelFL']
	for key, parent in (('Body', None), ('SteerFL', 'Body'), ('WheelFL', 'SteerFL'),
		('WheelRL', 'Body'), ('DrvMotorcycleMudguard', 'SteerFL')):
		local = np.array(pivots[key]) - (pivots[parent] if parent else np.zeros(3))
		joint[key] = make_node(key, local)
		(joint[parent] if parent else rot).add_child(joint[key])
	for group in report['groups']:
		key = group['joint']
		rows = np.array(group['rows'])
		rows[:, :3] -= pivots[key]
		#the obj's split normals and uv seams are authoritative, including zero-area source faces
		shape = N.NiTriShape()
		shape.name = f'{name}_{key}_{group["material"]}'.encode()
		shape.flags = 14
		shape.scale = 1
		shape.rotation.set_identity()
		shape.set_properties(properties(name, group['material']))
		shape.data = N.NiTriShapeData()
		shape.data.num_vertices = len(rows)
		shape.data.has_vertices = shape.data.has_normals = True
		shape.data.vertices.update_size()
		shape.data.normals.update_size()
		shape.data.num_uv_sets = 1
		shape.data.uv_sets.update_size()
		shape.data.set_triangles(group['triangles'])
		for dst, src in zip(shape.data.vertices, rows[:, :3]):
			dst.x, dst.y, dst.z = map(float, src)
		for dst, src in zip(shape.data.normals, rows[:, 3:6]):
			dst.x, dst.y, dst.z = map(float, src)
		for dst, src in zip(shape.data.uv_sets[0], rows[:, 6:8]):
			dst.u, dst.v = map(float, src)
		shape.data.update_center_radius()
		shape.update_tangent_space()
		joint[key].add_child(shape)
	for key in ('WheelFL', 'WheelRL'):
		points = np.concatenate([np.array(g['rows'])[:, :3] for g in report['groups'] if g['joint'] == key
			and (name != 'shuriken' or g['material'] == 6)])
		contact(joint[key], points - pivots[key])
		joint[key].add_child(make_node('DrvWheelRest', joint[key].translation.as_list()))
	effects(name, joint, spec, report['wheels'])
	from author_motorcycle_features import rod
	stand_source = next(n for n in joint['Body'].children if isinstance(n, N.NiTriShape))
	for label, end in (('Up', (-35, 10, 18)), ('Down', (-20, 22, 3.8791936))):
		stand = make_node('DrvMotorcycleStand' + label, (0, 0, 0))
		if label == 'Down':
			stand.flags |= 1
		stand.add_child(rod(stand_source, 'Stand' + label, (-15, 10, 22), end, .7))
		joint['Body'].add_child(stand)
	#the proven one-body shell owns collision; its tyres are sampled separately by the drive solver
	body = root.collision_object.body
	points = np.concatenate([np.array(g['rows'])[:, :3] for g in report['groups'] if g['joint'] == 'Body'])
	points = points[(points[:, 2] < 70) & (np.abs(points[:, 1]) < 15)]
	body.shape, vertices, _ = convex_shape(points, 5)
	body.mass = spec['mass']
	body.motion_system = 3
	body.quality_type = 5
	body.translation.x = body.translation.y = body.translation.z = 0
	body.rotation.x = body.rotation.y = body.rotation.z = 0
	body.rotation.w = 1
	body.linear_damping = 0
	body.angular_damping = .05
	centre = (vertices.min(axis=0) + vertices.max(axis=0)) / 2
	body.center.x, body.center.y, body.center.z = map(float, centre)
	x, y, z = vertices.max(axis=0) - vertices.min(axis=0)
	for row in range(1, 4):
		for column in range(1, 5):
			setattr(body.inertia, f'm_{row}{column}', 0)
	body.inertia.m_11 = float(spec['mass'] * (y*y + z*z) / 12)
	body.inertia.m_22 = float(spec['mass'] * (x*x + z*z) / 12)
	body.inertia.m_33 = float(spec['mass'] * (x*x + y*y) / 12)
	for extra in root.get_extra_datas():
		if isinstance(extra, N.BSBound):
			lo, hi = np.array(report['bounds'])
			extra.center.x, extra.center.y, extra.center.z = map(float, (lo + hi) / 2)
			extra.dimensions.x, extra.dimensions.y, extra.dimensions.z = map(float, (hi - lo) / 2)
	out = ROOT / 'mod/meshes/drivables' / name
	out.mkdir(parents=True, exist_ok=True)
	if name in ('scrambler', 'shuriken'):
		from raise_light_motorcycle_chassis import apply
		apply(data, name)
	normalize_motorcycle_rig(root)
	#the rider preview uses -x forward and rigid bind geometry; niftools cannot import duplicate wheel-local bones
	root.rotation.m_11 = root.rotation.m_22 = -1
	with (WORK / name / 'rider_preview.nif').open('wb') as f:
		data.write(f)
	root.rotation.m_11 = root.rotation.m_22 = 1
	for wheel, shape, fraction, prefix, flat_shape in selected(root, name):
		radius = max(np.hypot(v.x, v.z) for v in shape.data.vertices)
		rig_wheel(root, wheel, shape, radius * fraction, prefix, flat_shape)
	output = out / f'{name}_onebody.nif'
	with output.open('wb') as f:
		data.write(f)
	check = load(output)
	fit_cycle_collision(check.roots[0], name)
	with output.open('wb') as f:
		check.write(f)
	#the wreck keeps the new bike's silhouette and UVs, with a darkened finish
	for block in root.tree():
		if isinstance(block, N.NiMaterialProperty):
			block.diffuse_color.r = block.diffuse_color.g = block.diffuse_color.b = .25
			block.specular_color.r = block.specular_color.g = block.specular_color.b = 0
	with (out / f'{name}_hulk.nif').open('wb') as f:
		data.write(f)
	summary = {k: v for k, v in report.items() if k != 'groups'}
	summary.update(spec, triangles=sum(len(g['triangles']) for g in report['groups']))
	if name in ('scrambler', 'shuriken'):
		from raise_light_motorcycle_chassis import raised_report
		summary = raised_report(json.loads(json.dumps(summary)))
	(WORK / name / 'build_report.json').write_text(json.dumps(summary, indent=2) + '\n')
	print(name, summary['triangles'], 'triangles', spec['mass'], 'kg')


if __name__ == '__main__':
	for name in SPECS:
		textures(name)
		build(name)
