import json
import math
import os
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).parent))
from build_corvega import parse_args, render_controls
from build_old_rusty_car import (add_bound, add_hulk_collision, align_actor_skeleton,
    configure_preview, count_triangles, create_armature, export_nif,
    flatten_body_nif, select_only, skin_mesh, world_bounds)
from build_buggy_replacement import configure_materials, patch_texture_paths, support_points
from build_hotrod_replacement import configure_glass

SCALE = 220.0
MATERIALS = {'T_Tire': 'tyres', 'T_Lights': 'lights', 'T_Underbody': 'underbody',
             'T_Inside': 'interior', 'T_Outside': 'exterior', 'T_Trunk': 'trunk'}
NS = {'c': 'http://www.collada.org/2005/11/COLLADASchema'}


def read_source(path):
    tree = ET.parse(path).getroot()
    groups = []
    for node in tree.findall('.//c:visual_scene/c:node', NS):
        instance = node.find('c:instance_geometry', NS)
        geometry = tree.find('.//c:geometry[@id="' + instance.get('url')[1:] + '"]/c:mesh', NS)
        sources = {}
        for source in geometry.findall('c:source', NS):
            values = list(map(float, source.find('c:float_array', NS).text.split()))
            stride = int(source.find('.//c:accessor', NS).get('stride'))
            sources[source.get('id')] = [values[i:i+stride] for i in range(0, len(values), stride)]
        triangles = geometry.find('c:triangles', NS)
        inputs = {entry.get('semantic'): (entry.get('source')[1:], int(entry.get('offset')))
                  for entry in triangles.findall('c:input', NS)}
        positions = sources[geometry.find('c:vertices/c:input', NS).get('source')[1:]]
        values = list(map(float, node.find('c:matrix', NS).text.split()))
        transform = Matrix([values[i:i+4] for i in range(0,16,4)])
        vertices = [transform @ Vector(p) for p in positions]
        normals = transform.to_3x3().inverted().transposed()
        indices = list(map(int, triangles.find('c:p', NS).text.split()))
        stride = max(value[1] for value in inputs.values()) + 1
        records = [indices[i:i+stride] for i in range(0, len(indices), stride)]
        faces = []
        for index in range(0, len(records), 3):
            face = records[index:index+3]
            if transform.determinant() < 0:
                face.reverse()
            faces.append([(r[inputs['VERTEX'][1]],
                           sources[inputs['TEXCOORD'][0]][r[inputs['TEXCOORD'][1]]],
                           (normals @ Vector(sources[inputs['NORMAL'][0]][r[inputs['NORMAL'][1]]])).normalized())
                          for r in face])
        key = MATERIALS[triangles.get('material').removesuffix('-material')]
        groups.append((key, vertices, faces))
    if sum(len(faces) for _, _, faces in groups) != 49996:
        raise ValueError('source triangle count changed')
    return groups


def prepare(path, materials):
    groups = read_source(path)
    ground = min(v.z for _, vertices, _ in groups for v in vertices)
    wheelgroup = next(group for group in groups if group[0] == 'tyres')
    def wheel(v):
        return 'Wheel' + ('F' if v.y > 0 else 'R') + ('L' if v.x < 0 else 'R')
    wheel_vertices = {name: [v for v in wheelgroup[1] if wheel(v) == name]
                      for name in ('WheelFL','WheelFR','WheelRL','WheelRR')}
    original_centres = {}
    for name, vertices in wheel_vertices.items():
        original_centres[name] = Vector([(min(v[i] for v in vertices) + max(v[i] for v in vertices))*.5 for i in range(3)])
    mid_y = sum(v.y for v in original_centres.values()) * .25
    transform = Matrix.Translation((-mid_y*SCALE, 0, -ground*SCALE)) @ Matrix.Rotation(-math.pi*.5, 4, 'Z') @ Matrix.Scale(SCALE, 4)
    normal_transform = transform.to_3x3().inverted().transposed()
    rows = []
    for key, vertices, faces in groups:
        batches = {}
        for face in faces:
            bone = wheel(vertices[face[0][0]]) if key == 'tyres' else 'Body'
            if key == 'tyres' and any(wheel(vertices[r[0]]) != bone for r in face):
                raise ValueError('wheel triangle crosses a wheel boundary')
            batches.setdefault(bone, []).append(face)
        for bone, batch in batches.items():
            used = sorted({r[0] for face in batch for r in face})
            remap = {value: index for index, value in enumerate(used)}
            name = f'Interceptor{key.title()}' if bone == 'Body' else bone + 'Tyres'
            mesh = bpy.data.meshes.new(name)
            mesh.from_pydata([transform @ vertices[index] for index in used], [],
                             [tuple(remap[r[0]] for r in face) for face in batch])
            mesh.uv_layers.new()
            for loop, record in zip(mesh.uv_layers.active.data, [r for face in batch for r in face]):
                loop.uv = record[1]
            for polygon in mesh.polygons:
                polygon.use_smooth = True
            mesh.normals_split_custom_set([(normal_transform @ r[2]).normalized() for face in batch for r in face])
            obj = bpy.data.objects.new(name, mesh)
            bpy.context.scene.collection.objects.link(obj)
            obj.data.materials.append(materials[key])
            obj.nif_object.flags = 0x8000E
            rows.append((obj, bone, key))
    centres = {name: transform @ centre for name, centre in original_centres.items()}
    radii = {name: (max(v.z for v in vertices)-min(v.z for v in vertices))*SCALE*.5
             for name, vertices in wheel_vertices.items()}
    return rows, centres, radii, {'source_triangles':49996, 'scale':SCALE,
        'source_ground':ground, 'source_axle_midpoint':mid_y,
        'source_to_game': [list(row) for row in transform]}


def main():
    args = parse_args()
    for path in (args.blend,args.skeleton,args.body,args.hulk,args.preview,args.controls_preview,args.report):
        Path(path).parent.mkdir(parents=True,exist_ok=True)
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete(use_global=False)
    scene = bpy.context.scene
    scene.niftools_scene.game = 'FALLOUT_NV'
    scene.niftools_scene.scale_correction = 1.0
    materials, wrecks = configure_materials(args.textures,'interceptor',MATERIALS.values())
    configure_glass(materials['lights'])
    configure_glass(wrecks['lights'])
    rows,centres,radii,report = prepare(args.input, materials)
    shapes = [row[0] for row in rows]
    bones = {obj.name:bone for obj,bone,key in rows}
    minimum,maximum = world_bounds(shapes)
    hull = support_points(shapes)
    ground = configure_preview(minimum,maximum,args.preview)
    scene.camera.data.ortho_scale = (maximum.x-minimum.x)*1.05
    scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value = 1.0
    scene.world.node_tree.nodes['Background'].inputs['Color'].default_value = (.3,.3,.3,1)
    for obj in scene.objects:
        if obj.type == 'LIGHT':
            obj.data.energy *= 40
    bpy.ops.render.render(write_still=True)
    render_controls(shapes,bones,centres,args.controls_preview)
    ground.hide_render = True
    root = bpy.data.objects.new('interceptor_hulk',None)
    scene.collection.objects.link(root)
    root.nif_object.nodetype = 'BSFadeNode'
    root.nif_object.flags = 0x8000E
    root.nif_object.bsxflags = 130
    for obj,bone,key in rows:
        obj.data.materials[0] = wrecks[key]
        obj.parent = root
    collision = add_hulk_collision(root,minimum,maximum)
    export_nif(args.hulk,[root,*shapes,collision])
    patch_texture_paths(args.hulk,'interceptor')
    for obj,bone,key in rows:
        obj.parent = None
        obj.data.materials[0] = materials[key]
    bpy.data.objects.remove(collision,do_unlink=True)
    bpy.data.objects.remove(root,do_unlink=True)
    armature = create_armature(centres)
    armature.data.name = 'interceptor_skeleton'
    for obj,bone,key in rows:
        skin_mesh(obj,armature,bone)
    controller_max = maximum.copy()
    controller_max.z = max(maximum.z, maximum.y-minimum.y-36)
    bound = add_bound(armature,minimum,controller_max)
    export_nif(args.skeleton,[armature,bound])
    align_actor_skeleton(args.skeleton)
    armature.name = 'interceptor'
    armature.nif_object.nodetype = 'NiNode'
    armature.nif_object.bsxflags = 0
    for obj in shapes:
        obj.nif_object.skeleton_root = armature.name
    export_nif(args.body,[armature,*shapes])
    flatten_body_nif(args.body)
    patch_texture_paths(args.body,'interceptor')
    bpy.ops.wm.save_as_mainfile(filepath=args.blend)
    report.update(prefix='interceptor',game_bounds={'minimum':list(minimum),'maximum':list(maximum)},
        controller_bounds={'minimum':list(minimum),'maximum':list(controller_max)},
        dimensions=list(maximum-minimum),wheel_centres={name:list(v) for name,v in centres.items()},
        wheel_radii=radii,geometry_bones=bones,geometry_materials={o.name:k for o,b,k in rows},
        render_triangles=sum(count_triangles(o) for o in shapes),support_hull=hull,
        support_hull_count=len(hull),materials=list(MATERIALS.values()))
    Path(args.report).write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))


if __name__ == '__main__':
    main()
