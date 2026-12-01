"""Build the wooden cart as a shafted onebody hull a horse can draw."""
import json
import os
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_alien_craft import make_shape, load, clone_block
from build_dynamic_wrecks import clipped_points, fit, shape_for, UNITS
from build_trailer import mesh_for, attach, tyre
from add_tire_fx_nodes import make_node
from build_marine_apc import scene_metrics
from build_horse_harness import Builder, HITCH_X, COUPLER_X, TUG_X, TRACE_HOOK_X, HOLDBACK_X, LOOP_RADIUS, STRAP, THICK
from cart_load import attach_piles, textured
import remap_cart_body

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/wooden_cart'
OUT = ROOT / 'mod/meshes/drivables/wooden_cart'
MASS = 180.0
WOOD = int(N.Fallout3HavokMaterial.MATWOOD)
#a spoked wheel is thin, the hull keeps a workable width
WHEEL_HALF_WIDTH = 5.0
LOOPS = ((TUG_X, STRAP), (TRACE_HOOK_X - 1, STRAP * 0.75), (HOLDBACK_X, STRAP))
LEATHER = (b'textures\\drivables\\hap_horse\\horse_saddle_d.dds', b'textures\\drivables\\hap_horse\\horse_saddle_n.dds')


def material(donor):
	props = []
	for source in donor.properties:
		if not isinstance(source, (N.BSShaderPPLightingProperty, N.NiMaterialProperty)):
			continue
		prop = clone_block(source)
		if isinstance(prop, N.BSShaderPPLightingProperty):
			prop.texture_set = clone_block(prop.texture_set)
			for i in range(prop.texture_set.num_textures):
				prop.texture_set.textures[i] = b''
			prop.texture_set.textures[0] = b'textures\\drivables\\cart_wooden_d.dds'
			prop.texture_set.textures[1] = b'textures\\drivables\\cart_wooden_n.dds'
			prop.shader_flags.sf_skinned = 0
		else:
			prop.name = b'cart_wooden'
			prop.alpha = 1
			prop.glossiness = 12
			prop.specular_color.r = prop.specular_color.g = prop.specular_color.b = .08
		props.append(prop)
	return props


def loops(shafts, properties):
	#harness loops are shaft fittings, they ride the wood whatever the horse does
	points = np.array(shafts['vertices'])
	build = Builder()
	for side in (1, -1):
		shaft = points[points[:, 1] * side > 0]
		stations = np.unique(np.round(shaft[:, 0]))
		centres = np.array([shaft[np.abs(shaft[:, 0] - x) < 1].mean(axis=0) for x in stations])
		for horse_x, width in LOOPS:
			x = COUPLER_X + (horse_x - HITCH_X)
			centre = (x, np.interp(x, stations, centres[:, 1]), np.interp(x, stations, centres[:, 2]))
			build.loop(centre, LOOP_RADIUS, width, THICK)
	source = dict(name='loops', vertices=build.positions, normals=build.normals, uvs=build.uvs, triangles=build.tris)
	return mesh_for(source, textured(properties, 'cart_loops', LEATHER))


def collision(root, donor, body_source, report, wheels, centre_of_mass):
	body = clone_block(donor)
	points = np.array(body_source['vertices'])
	tris = points[np.array(body_source['triangles'])] / UNITS
	low_x, high_x = report['body_minimum'][0], report['body_maximum'][0]
	cuts = [low_x, -30.0, 30.0, 80.0, high_x]
	shapes, hull = [], []
	for low, high in zip(cuts, cuts[1:]):
		clipped = clipped_points(tris, low / UNITS, high / UNITS)
		clipped = clipped[clipped[:, 0] <= high / UNITS + 1e-6]
		vertices, fitted = fit(clipped)
		shapes.append(shape_for(vertices, fitted, WOOD))
		hull.append((vertices * UNITS).tolist())
	for wheel in wheels.values():
		shapes.append(tyre(wheel['centre'], wheel['radius'], max(wheel['half_width'], WHEEL_HALF_WIDTH), WOOD))
	compound = N.bhkListShape()
	compound.material.material = WOOD
	compound.num_sub_shapes = compound.num_unknown_ints = len(shapes)
	compound.sub_shapes.update_size(); compound.unknown_ints.update_size()
	for i, shape in enumerate(shapes):
		compound.sub_shapes[i] = shape
	body.shape = compound
	body.translation.x = body.translation.y = body.translation.z = 0
	body.rotation.x = body.rotation.y = body.rotation.z = 0
	body.rotation.w = 1
	body.mass = MASS
	body.center.x, body.center.y, body.center.z = np.array(centre_of_mass) / UNITS
	extent = (np.array(report['body_maximum']) - np.array(report['body_minimum'])) / UNITS
	for row in range(3):
		for col in range(4):
			setattr(body.inertia, f'm_{row+1}{col+1}', 0)
	body.inertia.m_11 = MASS * (extent[1]**2 + extent[2]**2) / 12
	body.inertia.m_22 = MASS * (extent[0]**2 + extent[2]**2) / 12
	body.inertia.m_33 = MASS * (extent[0]**2 + extent[1]**2) / 12
	body.motion_system, body.quality_type = 3, 5
	body.linear_damping, body.angular_damping = 0, .05
	body.friction, body.restitution = .8, .04
	for filt in (body.havok_col_filter, body.havok_col_filter_copy):
		filt.layer = 35
		filt.flags_and_part_number = 0
	obj = N.bhkCollisionObject()
	obj.target, obj.body, obj.flags = root, body, 1
	root.collision_object = obj
	bsx = N.BSXFlags(); bsx.name = b'BSX'; bsx.integer_data = 146
	root.add_extra_data(bsx)
	return hull


def build():
	sources = json.loads((WORK / 'geometry.json').read_text())
	report = json.loads((WORK / 'source_report.json').read_text())
	donor_data = load(ROOT / 'mod/meshes/drivables/hotrod/hotrod_onebody.nif')
	donor_root = donor_data.roots[0]
	donor = next(n for n in donor_root.tree() if isinstance(n, N.NiTriShape)
		and not any(isinstance(p, N.NiAlphaProperty) for p in n.properties))
	data = N.Data(version=0x14020007, user_version=11, user_version_2=34)
	data.header.endian_type = 1
	root = N.BSFadeNode(); root.name = b'CartWooden'; root.flags = 14
	data.roots = [root]
	control = root
	for name in ('Bip01', 'Base', 'RotControl'):
		node = make_node(name, (0, 0, 0)); control.add_child(node); control = node
	body = make_node('Body', (0, 0, 0)); control.add_child(body)
	properties = material(donor)
	by_name = {s['name']: s for s in sources}
	wheels = {}
	for key, node_name in (('wheel_l', 'WheelRL'), ('wheel_r', 'WheelRR')):
		source = by_name[key]
		points = np.array(source['vertices']); low, high = points.min(axis=0), points.max(axis=0)
		pivot = (low + high) / 2
		wheels[node_name] = dict(centre=pivot.tolist(), radius=float(max(high[0] - low[0], high[2] - low[2]) / 2),
			half_width=float((high[1] - low[1]) / 2))
		spin = make_node(node_name, pivot); control.add_child(spin)
		attach(spin, 'CartWheel' + node_name[-1], mesh_for(source, properties), pivot)
	attach(body, 'CartBody', mesh_for(by_name['body'], properties))
	attach(body, 'CartShafts', mesh_for(by_name['shafts'], properties))
	attach(body, 'CartLoops', loops(by_name['shafts'], properties))
	piles = attach_piles(body, properties)
	centroid = report['centroid']
	centre_of_mass = (round(centroid[0]), 0.0, round(centroid[2]))
	hull = collision(root, donor_root.collision_object.body, by_name['body'], report, wheels, centre_of_mass)
	count, vertices, low, high = scene_metrics(root)
	bound = N.BSBound(); bound.name = b'BBX'
	bound.center.x, bound.center.y, bound.center.z = (low + high) / 2
	bound.dimensions.x, bound.dimensions.y, bound.dimensions.z = (high - low) / 2
	root.add_extra_data(bound)
	OUT.mkdir(parents=True, exist_ok=True)
	path = OUT / 'wooden_cart.nif'
	with path.open('wb') as stream:
		data.write(stream)
	return dict(file=str(path.relative_to(ROOT)), triangles=count, vertices=vertices,
		minimum=low.tolist(), maximum=high.tolist(), dimensions=(high - low).tolist(),
		wheels=wheels, coupler=report['coupler'], tip=report['tip'], support_hull=hull, mass=MASS,
		centre_of_mass=centre_of_mass, cargo_piles=piles)


def main():
	report = build()
	remap_cart_body.record()
	remap_cart_body.main()
	(WORK / 'build_report.json').write_text(json.dumps(report, indent=2) + '\n')
	print(json.dumps({k: v for k, v in report.items() if k != 'support_hull'}, indent=2))


if __name__ == '__main__':
	main()
