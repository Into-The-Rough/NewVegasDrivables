"""Build the plain racing kart using the fleet's measured-wheel NIF pipeline."""
import json
import math
import sys
from pathlib import Path
import bpy
from mathutils import Matrix, Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from build_old_rusty_car import (add_bound, add_hulk_collision, align_actor_skeleton,
    component_data, configure_material, configure_preview, count_triangles, create_armature,
    export_nif, flatten_body_nif, select_only, skin_mesh, world_bounds)
from build_golf_cart import subset_object
from build_hotrod_replacement import support_points

WORK = ROOT / 'assets/work/go_kart'
MESH = ROOT / 'mod/meshes/drivables/go_kart'
TEX = WORK / 'textures_png'
SCALE = .9


def patch_textures(path):
    import nifgen.formats.nif as nif
    from nifgen.formats.nif import classes
    with path.open('rb') as stream:
        data = nif.NifFile.from_stream(stream)
    for block in [b for root in data.roots for b in root.tree(unique=True)]:
        if isinstance(block, classes.BSShaderTextureSet):
            for i, texture in enumerate(block.textures):
                name = str(texture).replace('\\', '/').split('/')[-1]
                if name:
                    block.textures[i] = 'textures\\drivables\\' + name.replace('.png', '.dds')
    with path.open('wb') as stream:
        data.write(stream)


def main():
    WORK.mkdir(parents=True, exist_ok=True); MESH.mkdir(parents=True, exist_ok=True)
    bpy.ops.object.select_all(action='SELECT'); bpy.ops.object.delete(use_global=False)
    scene = bpy.context.scene
    scene.niftools_scene.game = 'FALLOUT_NV'; scene.niftools_scene.scale_correction = 1
    bpy.ops.wm.obj_import(filepath=str(ROOT / 'assets/source/go-kart/source/b38770b6f84d47c48e22753644d09784.obj'))
    source = next(o for o in scene.objects if o.type == 'MESH')
    source.data.transform(source.matrix_world); source.matrix_world = Matrix.Identity(4)
    parts = component_data(source)
    assert len(parts) == 68, 'source topology changed'
    #the obj importer produces width/up/length on x/-y/z; rotate without reflecting.
    rotation = Matrix(((0, 0, -1, 0), (1, 0, 0, 0), (0, -1, 0, 0), (0, 0, 0, 1)))
    transform = Matrix.Translation((7.956, 0, 1.2143265 * SCALE)) @ Matrix.Diagonal((SCALE, SCALE, SCALE, 1)) @ rotation
    assert transform.determinant() > 0
    source.data.transform(transform)
    materials = {key: configure_material('kart_' + key, str(TEX / ('kart_' + key + '_d.png')),
        str(TEX / ('kart_wheels_n.png' if key == 'wheels' else 'kart_flat_n.png')))
        for key in ('red', 'rubber', 'metal', 'engine', 'wheels', 'lamp', 'tail')}
    for material in materials.values():
        nodes = material.node_tree.nodes
        shader = next(n for n in nodes if n.type == 'BSDF_PRINCIPLED')
        normal_map = next(n for n in nodes if n.type == 'NORMAL_MAP')
        material.node_tree.links.new(normal_map.outputs['Normal'], shader.inputs['Normal'])
    groups = {'KartPaint': [9, 10, 62, 63], 'KartRubber': [0, 1, 2, 3, 11],
              'KartEngine': [4, 5, 6, 7, 8], 'WheelFL': [66], 'WheelFR': [65],
              'WheelRL': [67], 'WheelRR': [64]}
    used = {i for indices in groups.values() for i in indices}
    groups['KartFrame'] = [i for i in range(len(parts)) if i not in used]
    keys = {'KartPaint': 'red', 'KartRubber': 'rubber', 'KartEngine': 'engine', 'KartFrame': 'metal'}
    shapes = []
    centres, radii, widths = {}, {}, {}
    for name, indices in groups.items():
        vertices = {v for i in indices for v in parts[i]['vertices']}
        obj = subset_object(source, vertices, name)
        obj.data.materials.clear(); obj.data.materials.append(materials[keys.get(name, 'wheels')])
        for polygon in obj.data.polygons:
            polygon.material_index = 0
        if name.startswith('Wheel'):
            lo, hi = world_bounds([obj]); radius = (hi.z - lo.z) / 2
            obj.data.transform(Matrix.Translation((0, 0, -lo.z)))
            lo, hi = world_bounds([obj]); centres[name] = (lo + hi) / 2
            radii[name] = radius; widths[name] = (hi.y - lo.y) / 2
        shapes.append(obj)
    bpy.data.objects.remove(source, do_unlink=True)
    #small bolt-on lamps sit on the front bumper and rear chassis rail.
    lamps = {}
    for side, y in [('L', 24), ('R', -24)]:
        for prefix, x, z, material in [('Headlamp', 73, 15, 'lamp'), ('Taillamp', -66, 17, 'tail')]:
            bpy.ops.mesh.primitive_uv_sphere_add(segments=16, ring_count=8, location=(x, y, z))
            obj = bpy.context.object; obj.name = prefix + side
            obj.scale = (.85, 3.2, 2.2)
            obj.data.transform(obj.matrix_world); obj.matrix_world = Matrix.Identity(4)
            obj.data.materials.append(materials[material]); obj.nif_object.flags = 0x8000E
            shapes.append(obj); lamps[obj.name] = [x, y, z]
    minimum, maximum = world_bounds(shapes)
    ground = configure_preview(minimum, maximum, str(WORK / 'preview.png'))
    scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value = 1.3
    for light in bpy.data.lights: light.energy *= 4
    scene.camera.data.ortho_scale = (maximum.x - minimum.x) * 1.4
    scene.render.filepath = str(WORK / 'preview.png'); bpy.ops.render.render(write_still=True)
    ground.hide_render = True
    hulk = bpy.data.objects.new('KartHulk', None); scene.collection.objects.link(hulk)
    hulk.nif_object.nodetype = 'BSFadeNode'; hulk.nif_object.flags = 0x8000E; hulk.nif_object.bsxflags = 130
    for obj in shapes: obj.parent = hulk
    collision = add_hulk_collision(hulk, minimum, maximum)
    export_nif(str(MESH / 'go_kart_hulk.nif'), [hulk, *shapes, collision]); patch_textures(MESH / 'go_kart_hulk.nif')
    for obj in shapes: obj.parent = None
    bpy.data.objects.remove(collision, do_unlink=True); bpy.data.objects.remove(hulk, do_unlink=True)
    rig = create_armature(centres); rig.name = 'skeleton'; rig.data.name = 'go_kart_skeleton'
    for obj in shapes: skin_mesh(obj, rig, obj.name if obj.name.startswith('Wheel') else 'Body')
    bound = add_bound(rig, minimum, maximum)
    select_only([rig], rig); bpy.ops.wm.save_as_mainfile(filepath=str(WORK / 'go_kart.blend'))
    export_nif(str(MESH / 'skeleton.nif'), [rig, bound]); align_actor_skeleton(str(MESH / 'skeleton.nif'))
    rig.name = 'go_kart'; rig.nif_object.nodetype = 'NiNode'; rig.nif_object.bsxflags = 0
    for obj in shapes: obj.nif_object.skeleton_root = rig.name
    export_nif(str(MESH / 'go_kart.nif'), [rig, *shapes]); flatten_body_nif(str(MESH / 'go_kart.nif')); patch_textures(MESH / 'go_kart.nif')
    report = {'scale': SCALE, 'game_bounds': {'minimum': list(minimum), 'maximum': list(maximum)},
        'wheel_centres': {k: list(v) for k,v in centres.items()}, 'wheel_radii': radii,
        'wheel_half_widths': widths, 'support_hull': support_points(shapes), 'lamps': lamps,
        'render_triangles': sum(count_triangles(o) for o in shapes),
        'seat': [-13.6, 0, -20.0], 'wheel_grips': {'L': [16.5, 11.7, 40], 'R': [16.5, -11.7, 40]},
        'pedals': {'L': [52, 11, 10], 'R': [52, -11, 10]}}
    (WORK / 'build_report.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__': main()
