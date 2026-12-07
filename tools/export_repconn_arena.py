import argparse
import json
import os
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from repconn_arena_geometry import CENTER, Circuit, geometry, join, tile_origin, tiles
from repconn_arena_materials import mapped_uv
from build_stunt_ramp import make_material, count_triangles, select_only
from build_mega_ramps import loop_object, fixed_collision, write_nif
import build_mega_ramps


def batches(mesh):
    vertices, faces, uv = mesh
    for start in range(0,len(faces),3000):
        section=faces[start:start+3000]
        indices=sorted({i for f in section for i in f})
        remap={old:new for new,old in enumerate(indices)}
        yield [vertices[i] for i in indices], [tuple(remap[i] for i in f) for f in section], [uv[i] for i in indices]


def clear():
    #names carry into the nif shapes, so a later tile must not inherit a suffixed copy
    for obj in list(bpy.data.objects):
        data = obj.data
        bpy.data.objects.remove(obj)
        if isinstance(data, bpy.types.Mesh) and not data.users:
            bpy.data.meshes.remove(data)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--work', required=True)
    parser.add_argument('--textures', required=True)
    parser.add_argument('--meshes', required=True)
    args = parser.parse_args(sys.argv[sys.argv.index('--')+1:])
    os.makedirs(args.meshes, exist_ok=True)
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete(use_global=False)
    bpy.context.scene.niftools_scene.game = 'FALLOUT_NV'
    bpy.context.scene.niftools_scene.scale_correction = 1.0
    meshes = geometry(Circuit())
    materials = {}
    for name in meshes:
        diffuse = name+'.dds'
        normal = name+'_n.dds'
        for texture in (diffuse,normal):
            build_mega_ramps.TEXTURES[texture] = 'textures\\drivables\\repconn_arena\\'+texture
        materials[name] = make_material(name, os.path.join(args.textures,diffuse), os.path.join(args.textures,normal))
    #the barriers and deck share the exact visual surface; piers are outside both lanes
    whole = loop_object('ArenaCollision', join([meshes[n] for n in ('asphalt','wall','stands')]), None, None, 1.)
    select_only([whole],whole)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.mesh.remove_doubles(threshold=.001)
    bpy.ops.mesh.normals_make_consistent(inside=False)
    bpy.ops.object.mode_set(mode='OBJECT')
    collision = tiles(([tuple(v.co) for v in whole.data.vertices], [tuple(p.vertices) for p in whole.data.polygons],
                       [(0.,0.)]*len(whole.data.vertices)))
    clear()
    pieces = {name: tiles(mesh) for name, mesh in meshes.items()}
    keys = sorted(set(collision).union(*pieces.values()))
    report = {}
    for key in keys:
        clear()
        root = bpy.data.objects.new('RepconnArena', None)
        bpy.context.scene.collection.objects.link(root)
        #uvs are projected from arena positions so the tiles meet without a texture seam
        shift = tile_origin(key)-CENTER
        visible = []
        for name, tiled in pieces.items():
            if key not in tiled:
                continue
            for index,section in enumerate(batches(tiled[key])):
                obj = loop_object(name+str(index), section, materials[name], root, 1.)
                for face in obj.data.polygons:
                    for loop_index in face.loop_indices:
                        loop = obj.data.loops[loop_index]
                        vertex = obj.data.vertices[loop.vertex_index]
                        uv = obj.data.uv_layers.active.data[loop_index]
                        uv.uv = mapped_uv(name, vertex.co+Vector(shift), face.normal, uv.uv)
                obj.nif_object.flags = 0x8000E
                visible.append(obj)
        solid = None
        if key in collision:
            solid = loop_object('ArenaCollision', collision[key], None, root, 1.)
            fixed_collision(solid)
            solid.data.materials.clear()
            solid.data.materials.append(bpy.data.materials.get('FO_HAV_MAT_STONE') or bpy.data.materials.new('FO_HAV_MAT_STONE'))
        name = 'repconn_arena_%d%d' % key
        write_nif(name, args)
        report[name] = dict(cell=list(key), visual_triangles=sum(count_triangles(o) for o in visible),
                            collision_triangles=count_triangles(solid) if solid else 0)
    with open(os.path.join(args.work,'mesh_report.json'),'w') as f:
        json.dump(report,f,indent=2)
    print(report)

if __name__ == '__main__':
    main()
