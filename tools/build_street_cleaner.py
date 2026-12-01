import argparse
import hashlib
import json
import math
import os
import sys

import bmesh
import bpy
from bpy_extras.io_utils import axis_conversion
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_buggy_replacement import nif_geometry_counts, support_points
from build_golf_cart import subset_object
from build_old_rusty_car import (add_bound, add_hulk_collision, align_actor_skeleton,
    component_data, configure_preview, create_armature, flatten_body_nif,
    select_only, skin_mesh, world_bounds)
from build_patrol_car import export_nif, harvest_canonical_textures, import_nif_shapes, patch_texture_paths
from build_patrol_car import triangulate

GROUND_SHIFT = 44.1837043762207
SIDE_SHIFT = -0.4608306884765625
BRUSH = Vector((119.0, 0.0, 9.0))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', required=True)
    args = parser.parse_args(sys.argv[sys.argv.index('--') + 1:])
    work = os.path.join(args.root, 'assets/work/street_cleaner')
    target = os.path.join(args.root, 'mod/meshes/drivables/street_cleaner')
    source = os.path.join(work, 'source/streetcleaner01.nif')
    hulk_source = os.path.join(work, 'source/streetcleanerhulk01.nif')
    canonical = harvest_canonical_textures(source, hulk_source)
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete(use_global=False)
    scene = bpy.context.scene
    scene.niftools_scene.game = 'FALLOUT_NV'
    scene.niftools_scene.scale_correction = 1.0
    body = import_nif_shapes(source, ('StreetCleaner01:0',))['StreetCleaner01:0']
    body.data.transform(Matrix.Rotation(math.pi / 2, 4, 'Z'))
    source_triangles = len(body.data.polygons)
    with open(os.path.join(work, 'source_components.json'), 'w') as stream:
        json.dump([{'centre': list(c['centre']), 'dimensions': list(c['dimensions']), 'vertices': len(c['vertices'])} for c in component_data(body)], stream, indent=2)
    wheels = {}
    removed = set()
    for side, y in [('FL', -30.61092185974121), ('FR', 29.689260482788086)]:
        selected = set()
        for c in component_data(body):
            centre, dims = c['centre'], c['dimensions']
            if abs(centre.x + 20.6433048248291) < 0.1 and abs(centre.z + 26.929277420043945) < 0.1 and 33 < dims.z < 36 and abs(centre.y - y) < 8:
                selected.update(c['vertices'])
        if len(selected) < 50:
            raise RuntimeError(f'wheel {side} selection is incomplete: {len(selected)}')
        wheels['Wheel' + side] = subset_object(body, selected, 'Wheel' + side)
        removed.update(selected)
    mesh = bmesh.new()
    mesh.from_mesh(body.data)
    mesh.verts.ensure_lookup_table()
    bmesh.ops.delete(mesh, geom=[v for v in mesh.verts if v.index in removed], context='VERTS')
    mesh.to_mesh(body.data)
    mesh.free()
    #the scenery intake extends below the two tyres; raise its flexible skirt to the tyre plane
    skirt_vertices = 0
    for v in body.data.vertices:
        if v.co.x < -97 and v.co.z < -28:
            v.co.z += 10
            skirt_vertices += 1
    transform = Matrix.Translation((0, SIDE_SHIFT, GROUND_SHIFT)) @ Matrix.Rotation(math.pi, 4, 'Z')
    for obj in [body, *wheels.values()]:
        obj.data.transform(transform)
        obj.nif_object.flags = 0x8000E
    body.name = 'StreetCleanerBody'
    centres, radii, widths = {}, {}, {}
    for name, obj in wheels.items():
        lo, hi = world_bounds([obj])
        centres[name] = (lo + hi) * 0.5
        radii[name] = (hi.z - lo.z) * 0.5
        widths[name] = (hi.y - lo.y) * 0.5
    #the vanilla operator platform has no ground wheels; the restored support pair uses its own rubber
    for side, y in [('RL', 21), ('RR', -21)]:
        name = 'Wheel' + side
        donor = 'WheelFL' if y > 0 else 'WheelFR'
        obj = wheels[donor].copy()
        obj.data = wheels[donor].data.copy()
        bpy.context.scene.collection.objects.link(obj)
        obj.name = name
        centre = Vector((-114, y, 8))
        factor = 8 / radii[donor]
        obj.data.transform(Matrix.Translation(centre) @ Matrix.Scale(factor, 4) @ Matrix.Translation(-centres[donor]))
        wheels[name] = obj
        centres[name], radii[name], widths[name] = centre, 8.0, widths[donor] * factor
    bpy.ops.mesh.primitive_cylinder_add(vertices=24, radius=7, depth=132, location=BRUSH,
        rotation=(math.pi / 2, 0, 0))
    brush = bpy.context.object
    brush.name = 'StreetCleanerBrush'
    #bake the cylinder frame before skinning, which deliberately clears object transforms
    brush.data.transform(brush.matrix_world)
    brush.matrix_world = Matrix.Identity(4)
    bristles = bmesh.new()
    bristles.from_mesh(brush.data)
    for index in range(24):
        angle = index * math.tau / 24
        points = [BRUSH + Vector((radius * math.cos(angle), y, radius * math.sin(angle)))
            for radius, y in ((6, -66), (9, -66), (9, 66), (6, 66))]
        bristles.faces.new([bristles.verts.new(point) for point in points])
    bristles.to_mesh(brush.data)
    bristles.free()
    brush.data.materials.append(wheels['WheelFL'].data.materials[0])
    brush.nif_object.flags = 0x8000E
    triangulate(brush)
    armature = create_armature(centres)
    armature.data.name = 'street_cleaner_skeleton'
    select_only([armature], armature)
    bpy.ops.object.mode_set(mode='EDIT')
    bone = armature.data.edit_bones.new('SweepBrush')
    bone.tail = Vector((0, 0, 10))
    bone.matrix = Matrix.Translation(BRUSH) @ axis_conversion(from_forward='X', from_up='Y').to_4x4().inverted()
    bone.length = 10
    bone.parent = armature.data.edit_bones['RotControl']
    bpy.ops.object.mode_set(mode='OBJECT')
    objects = [body, *wheels.values(), brush]
    assignments = {body.name: 'Body', brush.name: 'SweepBrush', **{obj.name: name for name, obj in wheels.items()}}
    lo, hi = world_bounds(objects)
    hull = support_points([body, *wheels.values()])
    ground = configure_preview(lo, hi, os.path.join(work, 'preview.png'))
    scene.camera.data.ortho_scale = (hi.x - lo.x) * 1.4
    scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value = 1.25
    bpy.ops.object.light_add(type='SUN', rotation=(0.4, -0.5, -0.5))
    bpy.context.object.data.energy = 3
    bpy.context.object.data.angle = 0.3
    bpy.ops.render.render(write_still=True)
    ground.hide_render = True
    for obj in objects:
        skin_mesh(obj, armature, assignments[obj.name])
    bound = add_bound(armature, lo, hi)
    skeleton = os.path.join(target, 'skeleton.nif')
    select_only([armature], armature)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(work, 'street_cleaner_rigged.blend'))
    export_nif(skeleton, [armature, bound])
    align_actor_skeleton(skeleton)
    armature.name = 'street_cleaner'
    armature.nif_object.nodetype = 'NiNode'
    armature.nif_object.bsxflags = 0
    for obj in objects:
        obj.nif_object.skeleton_root = armature.name
    body_path = os.path.join(target, 'street_cleaner.nif')
    export_nif(body_path, [armature, *objects])
    flatten_body_nif(body_path)
    patch_texture_paths(body_path, canonical)
    hulks = list(import_nif_shapes(hulk_source, tuple('StreetCleanerHulk01' + suffix + ':0' for suffix in ('Front', 'Middle', 'BackA', 'BackB'))).values())
    for hulk in hulks:
        hulk.data.transform(Matrix.Rotation(math.pi / 2, 4, 'Z'))
        hulk.data.transform(transform)
    hulk_lo, hulk_hi = world_bounds(hulks)
    for hulk in hulks:
        hulk.data.transform(Matrix.Translation((0, 0, -hulk_lo.z)))
    hulk_hi.z -= hulk_lo.z
    hulk_lo.z = 0
    root = bpy.data.objects.new('StreetCleanerHulk', None)
    scene.collection.objects.link(root)
    root.nif_object.nodetype = 'BSFadeNode'
    root.nif_object.flags = 0x8000E
    root.nif_object.bsxflags = 130
    for hulk in hulks:
        hulk.nif_object.flags = 0x8000E
        hulk.parent = root
    collision = add_hulk_collision(root, hulk_lo, hulk_hi)
    hulk_path = os.path.join(target, 'street_cleaner_hulk.nif')
    export_nif(hulk_path, [root, *hulks, collision])
    patch_texture_paths(hulk_path, canonical)
    triangles, vertices = nif_geometry_counts(body_path)
    report = {
        'source_sha256': hashlib.sha256(open(source, 'rb').read()).hexdigest(),
        'source_hulk_sha256': hashlib.sha256(open(hulk_source, 'rb').read()).hexdigest(),
        'source_triangles': source_triangles,
        'render_triangles': triangles, 'render_vertices': vertices,
        'game_bounds': {'minimum': list(lo), 'maximum': list(hi)},
        'hulk_bounds': {'minimum': list(hulk_lo), 'maximum': list(hulk_hi)},
        'wheel_centres': {n: list(p) for n, p in centres.items()},
        'wheel_radii': radii, 'wheel_half_widths': widths,
        'brush_pivot': list(BRUSH), 'brush_axis': 'Y',
        'geometry_bones': assignments, 'support_hull': hull,
        'skirt_vertices_lifted': skirt_vertices,
        'source_transform': {'rotation_z_degrees': 180, 'translation': [0, SIDE_SHIFT, GROUND_SHIFT]},
        'textures': sorted(set(canonical.values())),
        'seat_surface': [-115.56, -0.36, GROUND_SHIFT + 6],
        'steering_centre': [-88.3, 0.51, GROUND_SHIFT + 29.73],
        'foot_pedals': [-68.2, 0.4, GROUND_SHIFT - 15.2],
    }
    with open(os.path.join(work, 'build_report.json'), 'w') as stream:
        json.dump(report, stream, indent=2)
        stream.write('\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
