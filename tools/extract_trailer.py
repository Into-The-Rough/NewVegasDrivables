"""Extract the M8A1 trailer FBX (Unreal export) into FNV-frame parts for the NIF builder.

Runs inside Blender:
	blender --background --python tools/extract_trailer.py

The FBX is one skinned mesh in metres with the tongue along -Y. Each vertex goes to its
dominant bone, the body, both wheels and the stand (the telescoping foot folds with it).
The result is +X forward at FNV scale with the origin on the ground under the axle."""
import json
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/m8a1_trailer'
SOURCE = WORK / 'export/SK_M8A1_Trailer.fbx'
SCALE = 70.0
#tongue -Y -> +X, handedness preserved
ROT = Matrix(((0, -1, 0, 0), (1, 0, 0, 0), (0, 0, 1, 0), (0, 0, 0, 1)))
PARTS = {'Body': 'body', 'Wheel_L': 'wheel_l', 'Wheel_R': 'wheel_r', 'Stand': 'stand', 'Retract': 'stand'}


def dominant_group(vertex, names):
	best, weight = None, 0
	for entry in vertex.groups:
		if entry.weight > weight:
			best, weight = names[entry.group], entry.weight
	return best


def main():
	bpy.ops.wm.read_factory_settings(use_empty=True)
	bpy.ops.wm.fbx_import(filepath=str(SOURCE))
	mesh_obj = next(o for o in bpy.context.scene.objects if o.type == 'MESH')
	arm = next(o for o in bpy.context.scene.objects if o.type == 'ARMATURE')
	world = Matrix.Scale(SCALE, 4) @ ROT @ mesh_obj.matrix_world
	bone_world = Matrix.Scale(SCALE, 4) @ ROT @ arm.matrix_world
	heads = {b.name: (bone_world @ b.head_local) for b in arm.data.bones}
	axle_x = heads['Wheel_L'].x
	mesh = mesh_obj.data
	mesh.calc_loop_triangles()
	low_z = min((world @ v.co).z for v in mesh.vertices)
	shift = Vector((-axle_x, 0, -low_z))
	matrix = Matrix.Translation(shift) @ world
	normal_matrix = matrix.to_3x3().inverted().transposed()
	assert matrix.determinant() > 0
	names = [g.name for g in mesh_obj.vertex_groups]
	parts = {}
	uv = mesh.uv_layers['DiffuseUV']
	for tri in mesh.loop_triangles:
		owners = {dominant_group(mesh.vertices[mesh.loops[l].vertex_index], names) for l in tri.loops}
		owner = sorted(owners, key=lambda n: ('Body', 'Stand', 'Retract', 'Wheel_L', 'Wheel_R').index(n))[-1]
		part = parts.setdefault(PARTS[owner], dict(vertices=[], normals=[], uvs=[], triangles=[], lookup={}))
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
	result = []
	for name, part in parts.items():
		part.pop('lookup')
		result.append(dict(name=name, **part))
	pivots = {PARTS.get(k, k).replace('stand', 'stand' if k == 'Stand' else 'retract'): tuple(Matrix.Translation(shift) @ v) for k, v in heads.items()}
	pivots['stand'] = tuple(Matrix.Translation(shift) @ heads['Stand'])
	pivots['retract'] = tuple(Matrix.Translation(shift) @ heads['Retract'])
	all_points = [Vector(v) for p in result for v in p['vertices']]
	low = Vector((min(p.x for p in all_points), min(p.y for p in all_points), min(p.z for p in all_points)))
	high = Vector((max(p.x for p in all_points), max(p.y for p in all_points), max(p.z for p in all_points)))
	wheel = next(p for p in result if p['name'] == 'wheel_l')
	wp = [Vector(v) for v in wheel['vertices']]
	wheel_low = Vector((min(p.x for p in wp), min(p.y for p in wp), min(p.z for p in wp)))
	wheel_high = Vector((max(p.x for p in wp), max(p.y for p in wp), max(p.z for p in wp)))
	body = next(p for p in result if p['name'] == 'body')
	tip = [Vector(v) for v in body['vertices'] if v[0] > high.x - 12]
	coupler = (sum(tip, Vector()) / len(tip))
	report = dict(parts={p['name']: dict(vertices=len(p['vertices']), triangles=len(p['triangles'])) for p in result},
		pivots={k: list(v) for k, v in pivots.items()}, minimum=list(low), maximum=list(high),
		wheel_radius=float((wheel_high.z - wheel_low.z) / 2), wheel_half_width=float((wheel_high.y - wheel_low.y) / 2),
		wheel_centre=list((wheel_low + wheel_high) / 2), coupler=list(coupler), coupler_tip_x=float(high.x))
	(WORK / 'geometry.json').write_text(json.dumps(result, separators=(',', ':')), encoding='utf-8')
	(WORK / 'source_report.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
	#scene for previews: one object per part in the FNV frame
	for obj in tuple(bpy.context.scene.objects):
		bpy.data.objects.remove(obj, do_unlink=True)
	for part in result:
		me = bpy.data.meshes.new(part['name'])
		me.from_pydata(part['vertices'], [], part['triangles'])
		ob = bpy.data.objects.new(part['name'], me)
		bpy.context.scene.collection.objects.link(ob)
	sys.path.insert(0, str(ROOT / 'tools'))
	from build_old_rusty_car import configure_preview, world_bounds, look_at
	bpy.ops.object.light_add(type='SUN', location=(300, -400, 500))
	bpy.context.object.data.energy = 2.5
	look_at(bpy.context.object, Vector((0, 0, 60)))
	configure_preview(low, high, str(WORK / 'source_preview.png'))
	bpy.context.scene.camera.data.ortho_scale = (high.x - low.x) * 1.55
	bpy.ops.render.render(write_still=True)
	stand = bpy.data.objects['stand']
	pivot = Vector(pivots['stand'])
	stand.matrix_world = Matrix.Translation(pivot) @ Matrix.Rotation(-1.5708, 4, 'Y') @ Matrix.Translation(-pivot)
	bpy.context.scene.render.filepath = str(WORK / 'stand_up_preview.png')
	bpy.ops.render.render(write_still=True)
	bpy.ops.wm.save_as_mainfile(filepath=str(WORK / 'trailer.blend'))
	print('TRAILER ' + json.dumps(report))


if __name__ == '__main__':
	main()
