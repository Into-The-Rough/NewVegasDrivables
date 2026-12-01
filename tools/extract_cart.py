"""Extract the Sketchfab wooden cart FBX into FNV-frame parts for the NIF builder.

Runs inside Blender:
	blender --background --python tools/extract_cart.py

The FBX is three unskinned meshes in metres at twice life size with the shafts along -X.
The body mesh splits by connected component into the box (with the axle mesh) and the
two shafts, the wheel mesh splits by side. The result is +X forward at FNV scale with
the origin on the ground under the axle."""
import json
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/wooden_cart'
SOURCE = ROOT / 'assets/source/wooden-cart/source/unpacked/cart.fbx'
#half the source size, wheels of one metre and shafts at a horse's girth
SCALE = 35.0
#shafts -X -> +X, handedness preserved
ROT = Matrix(((-1, 0, 0, 0), (0, -1, 0, 0), (0, 0, 1, 0), (0, 0, 0, 1)))
#the shafts bear on the harness this far behind their tips
SHAFT_BEARING = 80.0
#a component reaching this far ahead of the axle is a shaft
SHAFT_REACH = 200.0


def components(mesh):
	parent = list(range(len(mesh.vertices)))

	def find(a):
		while parent[a] != a:
			parent[a] = parent[parent[a]]
			a = parent[a]
		return a

	for edge in mesh.edges:
		a, b = find(edge.vertices[0]), find(edge.vertices[1])
		if a != b:
			parent[a] = b
	return [find(i) for i in range(len(mesh.vertices))]


def collect(parts, name, obj, matrix, triangles):
	mesh = obj.data
	normal_matrix = matrix.to_3x3().inverted().transposed()
	uv = mesh.uv_layers[0]
	part = parts.setdefault(name, dict(vertices=[], normals=[], uvs=[], triangles=[], lookup={}))
	for tri in triangles:
		indices = []
		for loop in tri.loops:
			pos = matrix @ mesh.vertices[mesh.loops[loop].vertex_index].co
			normal = (normal_matrix @ mesh.corner_normals[loop].vector).normalized()
			tex = tuple(uv.data[loop].uv)
			key = (*(round(c, 4) for c in pos), *(round(c, 3) for c in normal), *(round(c, 5) for c in tex))
			if key not in part['lookup']:
				part['lookup'][key] = len(part['vertices'])
				part['vertices'].append(tuple(pos)); part['normals'].append(tuple(normal)); part['uvs'].append((tex[0], 1 - tex[1]))
			indices.append(part['lookup'][key])
		part['triangles'].append(indices)


def bounds(points):
	low = Vector((min(p.x for p in points), min(p.y for p in points), min(p.z for p in points)))
	high = Vector((max(p.x for p in points), max(p.y for p in points), max(p.z for p in points)))
	return low, high


def main():
	bpy.ops.wm.read_factory_settings(use_empty=True)
	bpy.ops.wm.fbx_import(filepath=str(SOURCE))
	meshes = [o for o in bpy.context.scene.objects if o.type == 'MESH']
	assert len(meshes) == 3, [o.name for o in meshes]
	frame = Matrix.Scale(SCALE, 4) @ ROT
	#the wheel mesh is the one whose rims reach lowest
	wheel_obj = min(meshes, key=lambda o: min((frame @ o.matrix_world @ v.co).z for v in o.data.vertices))
	wheel_points = [frame @ wheel_obj.matrix_world @ v.co for v in wheel_obj.data.vertices]
	low, high = bounds(wheel_points)
	shift = Vector((-(low.x + high.x) / 2, -(low.y + high.y) / 2, -low.z))
	parts = {}
	for obj in meshes:
		matrix = Matrix.Translation(shift) @ frame @ obj.matrix_world
		assert matrix.determinant() > 0
		mesh = obj.data
		mesh.calc_loop_triangles()
		if obj is wheel_obj:
			for tri in mesh.loop_triangles:
				centre = sum((matrix @ mesh.vertices[i].co for i in tri.vertices), Vector()) / 3
				collect(parts, 'wheel_l' if centre.y > 0 else 'wheel_r', obj, matrix, [tri])
			continue
		owner = components(mesh)
		reach = {}
		for i, v in enumerate(mesh.vertices):
			x = (matrix @ v.co).x
			reach[owner[i]] = max(reach.get(owner[i], -1e9), x)
		for tri in mesh.loop_triangles:
			name = 'shafts' if reach[owner[tri.vertices[0]]] > SHAFT_REACH else 'body'
			collect(parts, name, obj, matrix, [tri])
	result = []
	for name, part in parts.items():
		part.pop('lookup')
		result.append(dict(name=name, **part))
	by_name = {p['name']: p for p in result}
	all_points = [Vector(v) for p in result for v in p['vertices']]
	low, high = bounds(all_points)
	wheel = [Vector(v) for v in by_name['wheel_l']['vertices']]
	wlow, whigh = bounds(wheel)
	shafts = [Vector(v) for v in by_name['shafts']['vertices']]
	tip_x = max(p.x for p in shafts)
	tips = [p for p in shafts if p.x > tip_x - 10]
	bearing = [p for p in shafts if abs(p.x - (tip_x - SHAFT_BEARING)) < 10]
	coupler = (tip_x - SHAFT_BEARING, 0.0, sum(p.z for p in bearing) / len(bearing))
	tip = (tip_x, sum(abs(p.y) for p in tips) / len(tips), sum(p.z for p in tips) / len(tips))
	#surface centroid of the box and shafts, the hull's authored centre of mass
	weight, centroid = 0.0, Vector()
	for name in ('body', 'shafts'):
		part = by_name[name]
		verts = [Vector(v) for v in part['vertices']]
		for a, b, c in part['triangles']:
			area = (verts[b] - verts[a]).cross(verts[c] - verts[a]).length / 2
			centroid += (verts[a] + verts[b] + verts[c]) / 3 * area
			weight += area
	centroid /= weight
	body_points = [Vector(v) for v in by_name['body']['vertices']]
	blow, bhigh = bounds(body_points)
	report = dict(parts={p['name']: dict(vertices=len(p['vertices']), triangles=len(p['triangles'])) for p in result},
		minimum=list(low), maximum=list(high), body_minimum=list(blow), body_maximum=list(bhigh),
		wheel_radius=float((whigh.z - wlow.z) / 2), wheel_half_width=float((whigh.y - wlow.y) / 2),
		wheel_centre=list((wlow + whigh) / 2), coupler=list(coupler), tip=list(tip),
		centroid=list(centroid), scale=SCALE, shaft_bearing=SHAFT_BEARING)
	WORK.mkdir(parents=True, exist_ok=True)
	(WORK / 'geometry.json').write_text(json.dumps(result, separators=(',', ':')), encoding='utf-8')
	(WORK / 'source_report.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
	for obj in tuple(bpy.context.scene.objects):
		bpy.data.objects.remove(obj, do_unlink=True)
	for part in result:
		me = bpy.data.meshes.new(part['name'])
		me.from_pydata(part['vertices'], [], part['triangles'])
		ob = bpy.data.objects.new(part['name'], me)
		bpy.context.scene.collection.objects.link(ob)
	sys.path.insert(0, str(ROOT / 'tools'))
	from build_old_rusty_car import configure_preview, look_at
	bpy.ops.object.light_add(type='SUN', location=(300, -400, 500))
	bpy.context.object.data.energy = 2.5
	look_at(bpy.context.object, Vector((0, 0, 60)))
	configure_preview(low, high, str(WORK / 'source_preview.png'))
	bpy.context.scene.camera.data.ortho_scale = (high.x - low.x) * 1.55
	bpy.ops.render.render(write_still=True)
	bpy.ops.wm.save_as_mainfile(filepath=str(WORK / 'cart.blend'))
	print('CART ' + json.dumps(report))


if __name__ == '__main__':
	main()
