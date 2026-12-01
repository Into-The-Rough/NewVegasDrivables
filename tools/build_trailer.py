"""Build the M8A1 cargo trailer as a towable onebody hull."""
import json
import os
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_alien_craft import Mesh, make_shape, load, clone_block
from build_phys_proxy import convex_shape
from build_dynamic_wrecks import clipped_points, fit, shape_for, UNITS
from add_tire_fx_nodes import make_node
from build_marine_apc import scene_metrics

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/m8a1_trailer'
OUT = ROOT / 'mod/meshes/drivables/trailer_m8a1'
MASS = 250.0
#the lunette eye is the coupling, its centre from the source report
CENTRE_OF_MASS = (14.0, 0.0, 42.0)
#the tongue hull stops this far short of the eye so it never meets the tug's bumper
TONGUE_CLEARANCE = 15.0


def material(donor, wreck=False):
	props = []
	for source in donor.properties:
		if not isinstance(source, (N.BSShaderPPLightingProperty, N.NiMaterialProperty)):
			continue
		prop = clone_block(source)
		if isinstance(prop, N.BSShaderPPLightingProperty):
			prop.texture_set = clone_block(prop.texture_set)
			for i in range(prop.texture_set.num_textures):
				prop.texture_set.textures[i] = b''
			prop.texture_set.textures[0] = b'textures\\drivables\\trailer_m8a1_d.dds'
			prop.texture_set.textures[1] = b'textures\\drivables\\trailer_m8a1_n.dds'
			prop.shader_flags.sf_skinned = 0
		else:
			prop.name = b'trailer_m8a1'
			prop.alpha = 1
			prop.glossiness = 20
			prop.specular_color.r = prop.specular_color.g = prop.specular_color.b = .12
		props.append(prop)
	return props


def mesh_for(source, properties):
	return Mesh(source['name'], np.array(source['vertices']), np.array(source['normals']),
		None, np.array(source['uvs']), np.array(source['triangles']), properties)


def attach(parent, name, mesh, pivot=(0, 0, 0)):
	shape = make_shape(name, mesh)
	shape.translation.x, shape.translation.y, shape.translation.z = -np.array(pivot)
	parent.add_child(shape)
	return shape


def tyre(centre, radius, half_width, material=N.Fallout3HavokMaterial.MATRUBBERBALL):
	#fnv convex init (0xccdf20) forces .1 of convex radius
	radius, half = radius - .1 * 7, half_width - .1 * 7
	points = []
	for side, radial in ((-half, radius - 3), (-half + 6, radius), (half - 6, radius), (half, radius - 3)):
		for angle in np.arange(32) * np.pi / 16:
			points.append(np.array(centre) + (radial * np.cos(angle), side, radial * np.sin(angle)))
	return convex_shape(np.array(points), material)[0]


def collision(root, donor, body_source, report, wheels):
	body = clone_block(donor)
	points = np.array(body_source['vertices'])
	tris = points[np.array(body_source['triangles'])] / UNITS
	coupler_x = report['coupler'][0]
	cuts = [report['minimum'][0], -10.0, 30.0, 90.0, coupler_x - TONGUE_CLEARANCE]
	shapes, hull = [], []
	for low, high in zip(cuts, cuts[1:]):
		clipped = clipped_points(tris, low / UNITS, high / UNITS)
		clipped = clipped[clipped[:, 0] <= high / UNITS + 1e-6]
		vertices, fitted = fit(clipped)
		shapes.append(shape_for(vertices, fitted, 5))
		hull.append((vertices * UNITS).tolist())
	for wheel in wheels.values():
		shapes.append(tyre(wheel['centre'], wheel['radius'], wheel['half_width']))
	compound = N.bhkListShape()
	compound.material.material = 5
	compound.num_sub_shapes = compound.num_unknown_ints = len(shapes)
	compound.sub_shapes.update_size(); compound.unknown_ints.update_size()
	for i, shape in enumerate(shapes):
		compound.sub_shapes[i] = shape
	body.shape = compound
	body.translation.x = body.translation.y = body.translation.z = 0
	body.rotation.x = body.rotation.y = body.rotation.z = 0
	body.rotation.w = 1
	body.mass = MASS
	body.center.x, body.center.y, body.center.z = np.array(CENTRE_OF_MASS) / UNITS
	extent = (np.array(report['maximum']) - np.array(report['minimum'])) / UNITS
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
	root = N.BSFadeNode(); root.name = b'TrailerM8A1'; root.flags = 14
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
		attach(spin, 'TrailerTyre' + node_name[-1], mesh_for(source, properties), pivot)
	attach(body, 'TrailerBody', mesh_for(by_name['body'], properties))
	stand_pivot = report['pivots']['stand']
	stand = make_node('Stand', stand_pivot); body.add_child(stand)
	attach(stand, 'TrailerStand', mesh_for(by_name['stand'], properties), stand_pivot)
	hull = collision(root, donor_root.collision_object.body, by_name['body'], report, wheels)
	count, vertices, low, high = scene_metrics(root)
	bound = N.BSBound(); bound.name = b'BBX'
	bound.center.x, bound.center.y, bound.center.z = (low + high) / 2
	bound.dimensions.x, bound.dimensions.y, bound.dimensions.z = (high - low) / 2
	root.add_extra_data(bound)
	OUT.mkdir(parents=True, exist_ok=True)
	path = OUT / 'trailer_m8a1.nif'
	with path.open('wb') as stream:
		data.write(stream)
	return dict(file=str(path.relative_to(ROOT)), triangles=count, vertices=vertices,
		minimum=low.tolist(), maximum=high.tolist(), dimensions=(high - low).tolist(),
		wheels=wheels, coupler=report['coupler'], stand_pivot=stand_pivot,
		stand_foot=report['pivots']['retract'], support_hull=hull, mass=MASS,
		centre_of_mass=CENTRE_OF_MASS, tongue_clearance=TONGUE_CLEARANCE)


def main():
	report = build()
	(WORK / 'build_report.json').write_text(json.dumps(report, indent=2) + '\n')
	print(json.dumps({k: v for k, v in report.items() if k != 'support_hull'}, indent=2))


if __name__ == '__main__':
	main()
