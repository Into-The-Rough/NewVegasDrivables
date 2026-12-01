"""Extract the supplied H1 FBX at its authored metre scale for the FNV builder."""
import json
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/hummer-h1-monster-truck'
SOURCE = WORK / 'source'
SCALE = 70.0
GROUND = -0.07615924626588821
ROT = Matrix(((0, -1, 0, 0), (1, 0, 0, 0), (0, 0, 1, 0), (0, 0, 0, 1)))


def material(key):
    mat = bpy.data.materials.new('Hummer_' + key)
    mat.use_nodes = True
    shader = mat.node_tree.nodes.get('Principled BSDF')
    shader.inputs['Roughness'].default_value = .72
    if key == 'glass':
        shader.inputs['Base Color'].default_value = (.12, .18, .20, 1)
        shader.inputs['Alpha'].default_value = .18
        mat.surface_render_method = 'DITHERED'
    else:
        texture = {'body': 'car_monster_hummer_h1_livery02_df_Out.png',
                   'paint': 'car_monster_hummer_h1_livery02_occ_Out.png',
                   'tires': 'car_tires_df_Out.png',
                   'lights': 'car_monster_hummer_h1_glows_Out.png'}[key]
        image = mat.node_tree.nodes.new('ShaderNodeTexImage')
        image.image = bpy.data.images.load(str(SOURCE / 'textures' / texture))
        mat.node_tree.links.new(image.outputs['Color'], shader.inputs['Base Color'])
    return mat


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.wm.fbx_import(filepath=str(SOURCE / 'source/h1.fbx'))
    materials = {key: material(key) for key in ('body', 'paint', 'tires', 'lights', 'glass')}
    result = []
    meshes = [o for o in bpy.context.scene.objects if o.type == 'MESH']
    for obj in meshes:
        if obj.name.endswith('_license'):
            bpy.data.objects.remove(obj, do_unlink=True)
            continue
        mesh = obj.data
        mesh.calc_loop_triangles()
        matrix = Matrix.Translation((0, 0, -GROUND*SCALE)) @ Matrix.Diagonal((SCALE, SCALE, SCALE, 1)) @ ROT @ obj.matrix_world
        normal_matrix = matrix.to_3x3().inverted().transposed()
        vertices, normals, uvs, triangles, lookup = [], [], [], [], {}
        uv = mesh.uv_layers.active
        for tri in mesh.loop_triangles:
            indices = []
            for loop in tri.loops:
                pos = matrix @ mesh.vertices[mesh.loops[loop].vertex_index].co
                normal = (normal_matrix @ mesh.corner_normals[loop].vector).normalized()
                tex = tuple(uv.data[loop].uv) if uv else (0.0, 0.0)
                key = (*pos, *normal, *tex)
                if key not in lookup:
                    lookup[key] = len(vertices)
                    vertices.append(tuple(pos)); normals.append(tuple(normal)); uvs.append((tex[0], 1-tex[1]))
                indices.append(lookup[key])
            if matrix.determinant() < 0:
                indices.reverse()
            triangles.append(indices)
        key = 'tires' if obj.name.endswith('_tires') else 'lights' if obj.name.endswith('_glows') else 'glass' if obj.name == 'glasses_glass' else 'paint' if obj.name.endswith('_carpaint') else 'body'
        result.append(dict(name=obj.name, material=key, vertices=vertices, normals=normals, uvs=uvs, triangles=triangles,
                           mirrored=matrix.determinant() < 0))
        mesh.transform(matrix)
        if matrix.determinant() < 0:
            mesh.flip_normals()
        obj.parent = None
        obj.matrix_world = Matrix.Identity(4)
        obj.modifiers.clear()
        mesh.materials.clear(); mesh.materials.append(materials[key])
    for obj in tuple(bpy.context.scene.objects):
        if obj.type != 'MESH':
            bpy.data.objects.remove(obj, do_unlink=True)
    (WORK / 'geometry.json').write_text(json.dumps(result, separators=(',', ':')), encoding='utf-8')
    bpy.ops.wm.save_as_mainfile(filepath=str(WORK / 'hummer.blend'))
    sys.path.insert(0, str(ROOT / 'tools'))
    from build_old_rusty_car import configure_preview, world_bounds, look_at
    low, high = world_bounds(list(bpy.context.scene.objects))
    bpy.ops.object.light_add(type='SUN', location=(300, -400, 500))
    bpy.context.object.data.energy = 2.5
    look_at(bpy.context.object, Vector((0, 0, 100)))
    configure_preview(low, high, str(WORK / 'source_preview.png'))
    bpy.context.scene.camera.data.ortho_scale = (high.x-low.x)*1.55
    bpy.ops.render.render(write_still=True)
    print('exported', len(result), 'meshes,', sum(len(m['triangles']) for m in result), 'triangles')


if __name__ == '__main__':
    main()
