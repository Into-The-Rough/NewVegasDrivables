"""Extract the two supplied OBJ bikes into measured, rigid mesh groups in Blender."""
import json
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).parent))
from build_old_rusty_car import component_data, world_bounds

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/new_bikes'


def owner(name, index, material, centre):
	if name == 'shuriken':
		if material in (1, 2, 3):
			return 'SteerFL'
		if material in (6, 7) or index == 402:
			return 'WheelFL' if centre.x > 0 else 'WheelRL'
		if 415 <= index <= 424:
			return 'DrvMotorcycleMudguard'
		if 23 <= index <= 70 or 130 <= index <= 135:
			return 'SteerFL'
	else:
		if index in (45, 46, 100, 102) or 51 <= index <= 99:
			return 'WheelFL'
		if index in (103, 105, 106, 182) or 111 <= index <= 159:
			return 'WheelRL'
		if index in (47, 48, 49, 50, 101, 188, 193, 200):
			return 'DrvMotorcycleMudguard'
		if index in (172, 174, 175, 180, 181, 203, 204) or 183 <= index <= 199:
			return 'SteerFL'
	return 'Body'


def main():
	for name, wheelbase in (('shuriken', 107.1), ('scrambler', 101.5)):
		work = WORK / name
		bpy.ops.wm.read_factory_settings(use_empty=True)
		bpy.ops.wm.obj_import(filepath=str(next((work / 'source').rglob('*.obj'))))
		source, = [o for o in bpy.context.scene.objects if o.type == 'MESH']
		source.matrix_world = Matrix.Identity(4)
		turn = Matrix(((0, 0, 1, 0), (1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 0, 1)))
		if name == 'scrambler':
			turn = Matrix.Rotation(3.141592653589793, 4, 'Z') @ turn
		assert turn.determinant() > 0
		source.data.transform(turn)
		parts = component_data(source)
		assert len(parts) == (425 if name == 'shuriken' else 207)
		tyres = (136, 393) if name == 'shuriken' else (99, 159)
		centres = [(parts[i]['minimum'] + parts[i]['maximum']) * .5 for i in tyres]
		scale = wheelbase / abs(centres[0].x - centres[1].x)
		lo, hi = world_bounds([source])
		shift = Vector((-(centres[0].x + centres[1].x) / 2, -(lo.y + hi.y) / 2, -lo.z))
		source.data.transform(Matrix.Diagonal((scale, scale, scale, 1)) @ Matrix.Translation(shift))
		parts = component_data(source)
		mesh = source.data
		mesh.calc_loop_triangles()
		owners = {}
		for index, part in enumerate(parts):
			material = mesh.polygons[part['polygons'][0]].material_index
			key = owner(name, index, material, (part['minimum'] + part['maximum']) * .5)
			for polygon in part['polygons']:
				owners[polygon] = key
		groups = {}
		for triangle in mesh.loop_triangles:
			key = (owners[triangle.polygon_index], triangle.material_index)
			group = groups.setdefault(key, {'rows': [], 'triangles': [], 'lookup': {}})
			face = []
			for loop_index in triangle.loops:
				loop = mesh.loops[loop_index]
				v = mesh.vertices[loop.vertex_index].co
				normal = mesh.corner_normals[loop_index].vector
				uv = mesh.uv_layers.active.data[loop_index].uv
				row = tuple(float(x) for x in (*v, *normal, uv.x, 1 - uv.y))
				if row not in group['lookup']:
					group['lookup'][row] = len(group['rows'])
					group['rows'].append(row)
				face.append(group['lookup'][row])
			group['triangles'].append(face)
		result = []
		for (joint, material), group in groups.items():
			del group['lookup']
			result.append(dict(joint=joint, material=material, **group))
		lo, hi = world_bounds([source])
		wheels = {}
		for joint, index in zip(('WheelFL', 'WheelRL'), tyres):
			part = parts[index]
			minimum, maximum = part['minimum'], part['maximum']
			if name == 'shuriken':
				vertices = [Vector(row[:3]) for group in result if group['joint'] == joint
					and group['material'] == 6 for row in group['rows']]
				minimum = Vector(min(v[a] for v in vertices) for a in range(3))
				maximum = Vector(max(v[a] for v in vertices) for a in range(3))
			wheels[joint] = {'centre': list((part['minimum'] + part['maximum']) * .5),
				'radius': (maximum.z - minimum.z) / 2,
				'half_width': (maximum.y - minimum.y) / 2}
		report = dict(name=name, scale=scale, bounds=[list(lo), list(hi)], wheels=wheels, groups=result)
		(work / 'geometry.json').write_text(json.dumps(report))
		print(name, 'wheelbase', wheelbase, 'wheels', wheels, 'triangles', len(mesh.loop_triangles))


if __name__ == '__main__':
	main()
