"""Run the approved Blender recipe and export triangle-corner attributes."""
import json
import math
import sys
from pathlib import Path
import bpy


def simplify(rec):
    mesh = bpy.data.meshes.new(rec['name'])
    mesh.from_pydata(rec['vertices'], [], rec['triangles'])
    mesh.update()
    uv = mesh.uv_layers.new(name='UVMap')
    colours = mesh.color_attributes.new(name='Tint', type='FLOAT_COLOR', domain='CORNER')
    for polygon in mesh.polygons:
        polygon.use_smooth = True
        for i in polygon.loop_indices:
            vertex = mesh.loops[i].vertex_index
            u, v = rec['uv'][vertex]
            uv.data[i].uv = (u, 1-v)
            colours.data[i].color = rec['colour'][vertex]
    #the approved preview normalised the NIF's stored normals on import
    import numpy as np
    normals = np.asarray(rec['normals'], dtype=float)
    normals /= np.linalg.norm(normals, axis=1)[:, None]
    mesh.normals_split_custom_set_from_vertices(normals)
    obj = bpy.data.objects.new(rec['name'], mesh)
    bpy.context.collection.objects.link(obj)
    bpy.context.view_layer.objects.active = obj
    planar = obj.modifiers.new('planar', 'DECIMATE')
    planar.decimate_type = 'DISSOLVE'
    planar.angle_limit = math.radians(.5)
    planar.delimit = {'NORMAL', 'UV'}
    bpy.ops.object.modifier_apply(modifier=planar.name)
    collapse = obj.modifiers.new('candidate', 'DECIMATE')
    collapse.ratio = .65
    collapse.use_collapse_triangulate = True
    bpy.ops.object.modifier_apply(modifier=collapse.name)
    return obj


def export(obj):
    mesh = obj.data
    mesh.calc_loop_triangles()
    result = dict(name=obj.name, vertices=[], normals=[], uv=[], colour=[], triangles=[])
    unique = {}
    for face in mesh.loop_triangles:
        indices = []
        for loop in face.loops:
            vertex = mesh.loops[loop].vertex_index
            p = tuple(mesh.vertices[vertex].co)
            normal = mesh.corner_normals[loop].vector.copy()
            if normal.length < 1e-12:
                raise ValueError(f'{obj.name}: zero corner normal')
            n = tuple(normal.normalized())
            u, v = mesh.uv_layers[0].data[loop].uv
            uv = (u, 1-v)
            colour = tuple(mesh.color_attributes['Tint'].data[loop].color)
            key = (vertex, n, uv, colour)
            if key not in unique:
                unique[key] = len(result['vertices'])
                for field, value in [('vertices', p), ('normals', n), ('uv', uv), ('colour', colour)]:
                    result[field].append(value)
            indices.append(unique[key])
        result['triangles'].append(indices)
    return result


def main():
    args = sys.argv[sys.argv.index('--')+1:]
    source, target = map(Path, args[:2])
    records = json.loads(source.read_text())
    bpy.ops.wm.read_factory_settings(use_empty=True)
    output = {}
    for vehicle, shapes in records.items():
        output[vehicle] = [export(simplify(rec)) for rec in shapes]
        print(vehicle, sum(len(r['triangles']) for r in output[vehicle]), 'triangles', flush=True)
    if len(args) > 2:
        with bpy.data.libraries.load(args[2], link=False) as (available, selected):
            selected.objects = [n for n in available.objects if n.startswith('CorvegaBay_') and n.endswith('_after')]
        assert len(selected.objects) == 6
        reviewed = {}
        for obj in selected.objects:
            rec = export(obj)
            rec['name'] = rec['name'].removesuffix('_after')
            reviewed[rec['name']] = rec
        output['corvega'] = [reviewed[r['name']] for r in records['corvega']]
    target.write_text(json.dumps(output), encoding='utf-8', newline='\n')


if __name__ == '__main__':
    main()
