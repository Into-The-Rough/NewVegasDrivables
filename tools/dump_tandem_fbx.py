"""Run inside Blender: write every mesh of the tandem bicycle FBX in source space, each cut to its share of triangles."""
import json
import sys

import bpy

source, ratios, output = sys.argv[sys.argv.index('--') + 1:]
ratios = json.loads(open(ratios).read())
bpy.ops.wm.read_homefile(use_empty=True)
bpy.ops.wm.fbx_import(filepath=source)
for obj in bpy.context.scene.objects:
	ratio = ratios.get(obj.name, 1.0) if obj.type == 'MESH' else 1.0
	if ratio < 1.0:
		modifier = obj.modifiers.new('cut', 'DECIMATE')
		modifier.decimate_type = 'COLLAPSE'
		modifier.ratio = ratio
		modifier.use_collapse_triangulate = True
depsgraph = bpy.context.evaluated_depsgraph_get()
parts = {}
for obj in bpy.context.scene.objects:
	if obj.type != 'MESH':
		continue
	evaluated = obj.evaluated_get(depsgraph)
	mesh = evaluated.to_mesh()
	mesh.calc_loop_triangles()
	world = obj.matrix_world
	normal_matrix = world.to_3x3().inverted().transposed()
	uv = mesh.uv_layers.active.data
	rows, triangles, index = [], [], {}
	for tri in mesh.loop_triangles:
		corner = []
		for loop in tri.loops:
			p = world @ mesh.vertices[mesh.loops[loop].vertex_index].co
			n = (normal_matrix @ mesh.corner_normals[loop].vector).normalized()
			t = uv[loop].uv
			row = tuple(round(v, 6) for v in (p.x, p.y, p.z, n.x, n.y, n.z, t.x, t.y))
			if row not in index:
				index[row] = len(rows)
				rows.append(row)
			corner.append(index[row])
		triangles.append(corner)
	parts[obj.name] = dict(rows=rows, triangles=triangles)
	evaluated.to_mesh_clear()
with open(output, 'w') as stream:
	json.dump(parts, stream)
