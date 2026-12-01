"""Fit an opaque canvas cover to the parked APC using the accepted matte material."""
import json
import math
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/apc-cover'
TEXTURES = ROOT / 'mod/textures/drivables/clutter'
OUTPUT = ROOT / 'mod/meshes/drivables/clutter/covered_apc.nif'
sys.path.insert(0, str(ROOT / 'tools'))
from build_hitching_post import make_material, make_collision, look_at
from build_tank_camouflage import mesh, preview_material


def surface(parts):
    vertices, triangles = [], []
    for part in parts:
        start = len(vertices)
        vertices.extend(part['vertices'])
        triangles.extend([[start + i for i in tri] for tri in part['triangles']])
    bvh = BVHTree.FromPolygons(vertices, triangles, all_triangles=True)
    low, high = np.min(vertices, axis=0), np.max(vertices, axis=0)
    nx, ny = 91, 55
    u, v = np.meshgrid(np.linspace(0, 1, nx), np.linspace(0, 1, ny))
    x = low[0] - 35 + (high[0] - low[0] + 70) * u + 4 * np.sin(v * 27)
    y = low[1] - 35 + (high[1] - low[1] + 70) * v + 4 * np.sin(u * 34)
    lower = np.zeros_like(x)
    for row in range(ny):
        for col in range(nx):
            for dx, dy in ((dx, dy) for dx in (-6, 0, 6) for dy in (-6, 0, 6)):
                hit, _, _, _ = bvh.ray_cast(Vector((x[row, col] + dx, y[row, col] + dy, high[2] + 50)), Vector((0, 0, -1)))
                if hit is not None:
                    lower[row, col] = max(lower[row, col], hit.z)
    #vertical hull faces and rails can fall between downward samples
    samples = np.asarray(vertices)
    cols = np.rint((samples[:, 0] - low[0] + 35) / (high[0] - low[0] + 70) * (nx - 1)).astype(int)
    rows = np.rint((samples[:, 1] - low[1] + 35) / (high[1] - low[1] + 70) * (ny - 1)).astype(int)
    for dx in range(-2, 3):
        for dy in range(-2, 3):
            np.maximum.at(lower, (np.clip(rows + dy, 1, ny - 2), np.clip(cols + dx, 1, nx - 2)), samples[:, 2])
    lower += 12
    edge = 5 + 3 * np.sin(u * 23 + v * 11) + 3 * np.sin(u * 17 - v * 8) ** 2
    z = np.maximum(lower, high[2] + 10)
    boundary = np.zeros_like(z, dtype=bool)
    boundary[[0, -1], :] = True
    boundary[:, [0, -1]] = True
    for _ in range(4000):
        z[boundary] = edge[boundary]
        relaxed = (z[:-2, 1:-1] + z[2:, 1:-1] + z[1:-1, :-2] + z[1:-1, 2:]) / 4 - .075
        z[1:-1, 1:-1] = np.maximum(relaxed, lower[1:-1, 1:-1])
    z += np.clip((z - lower) / 15, 0, 1) * (2.3 * np.sin(x * .2 + y * .04) + 1.4 * np.sin(y * .19 - x * .04))
    points = np.dstack((x, y, z)).reshape(-1, 3).tolist()
    faces = []
    for row in range(ny - 1):
        for col in range(nx - 1):
            a = row * nx + col
            faces.extend(((a, a + 1, a + nx + 1), (a, a + nx + 1, a + nx)))
    return points, faces, list(zip(u.flat, v.flat))


def main():
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete(use_global=False)
    scene = bpy.context.scene
    scene.niftools_scene.game = 'FALLOUT_NV'
    scene.niftools_scene.scale_correction = 1.0
    parts = json.loads((WORK / 'apc.json').read_text())
    points, faces, uv = surface(parts)
    material = make_material(str(TEXTURES / 'covered_hotrod_d.dds'), str(TEXTURES / 'covered_hotrod_n.dds'))
    material.name = 'WeatheredCanvas'
    material.nif_shader.specular = False
    cover = mesh('CoveredAPC', points, faces, uv, material)
    bpy.context.view_layer.objects.active = cover
    cover.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.unwrap(method='ANGLE_BASED', margin=.01)
    bpy.ops.object.mode_set(mode='OBJECT')
    #the source atlas has stretched padding outside its central fabric island
    for loop in cover.data.uv_layers.active.data:
        loop.uv = (.26 + .46 * loop.uv.x, .06 + .86 * loop.uv.y)
    root = bpy.data.objects.new('DrvCoveredAPC', None)
    scene.collection.objects.link(root)
    root.nif_object.nodetype = 'BSFadeNode'
    cover.parent = root
    collision, collision_triangles = make_collision(cover, root)
    collision.name = 'CoveredAPCCollision'
    result = bpy.ops.export_scene.nif(filepath=str(OUTPUT), animation='GEOM_NIF', force_dds=True,
        optimise_materials=True, stripify=False, epsilon=0.0, scale_correction=1.0,
        use_visible=True, use_renderable=False, plugin_log_level='INFO')
    assert 'FINISHED' in result
    import nifgen.formats.nif as NifFormat
    from nifgen.formats.nif import classes as N
    with OUTPUT.open('rb') as stream:
        data = NifFormat.NifFile.from_stream(stream)
    for block in [item for root in data.roots for item in root.tree(unique=True)]:
        if isinstance(block, N.BSShaderTextureSet):
            for i, path in enumerate(block.textures):
                name = str(path).replace('\\', '/').split('/')[-1]
                if name: block.textures[i] = 'textures\\drivables\\clutter\\' + name
        elif isinstance(block, N.NiTriShape):
            block.data.has_vertex_colors = True
            block.data.reset_field('vertex_colors')
            for color in block.data.vertex_colors:
                color.r = color.g = color.b = .65
                color.a = 1
        elif isinstance(block, N.BSShaderPPLightingProperty):
            block.shader_flags_2.vertex_colors = True
            block.shader_flags.specular = block.shader_flags.environment_mapping = False
            block.environment_map_scale = 0
        elif isinstance(block, N.NiMaterialProperty):
            block.specular_color.r = block.specular_color.g = block.specular_color.b = 0
            block.glossiness = 1
    data.validate()
    with OUTPUT.open('wb') as stream:
        data.write(stream)
    collision.hide_render = True
    preview_material(material, TEXTURES / 'covered_hotrod_d.dds')
    nodes, links = material.node_tree.nodes, material.node_tree.links
    multiply = nodes.new('ShaderNodeMixRGB')
    multiply.blend_type = 'MULTIPLY'
    multiply.inputs[0].default_value = 1
    multiply.inputs[2].default_value = (.65, .65, .65, 1)
    texture = next(n for n in nodes if n.type == 'TEX_IMAGE')
    shader = next(n for n in nodes if n.type == 'BSDF_PRINCIPLED')
    links.new(texture.outputs['Color'], multiply.inputs[1])
    links.new(multiply.outputs[0], shader.inputs['Base Color'])
    scene.render.engine = 'BLENDER_EEVEE'
    scene.render.resolution_x = 1200
    scene.render.resolution_y = 800
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'PNG'
    scene.world.use_nodes = True
    scene.world.node_tree.nodes['Background'].inputs['Color'].default_value = (.45, .5, .6, 1)
    scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value = .6
    bpy.ops.mesh.primitive_plane_add(size=20000, location=(0, 0, -1))
    ground = bpy.context.object
    ground_mat = bpy.data.materials.new('PreviewGround')
    ground_mat.diffuse_color = (.18, .145, .1, 1)
    ground.data.materials.append(ground_mat)
    bpy.ops.object.light_add(type='SUN')
    bpy.context.object.rotation_euler = (.5, -.5, -.4)
    bpy.context.object.data.energy = 2
    bpy.ops.object.camera_add()
    scene.camera = bpy.context.object
    scene.camera.data.type = 'ORTHO'
    scene.camera.data.ortho_scale = 770
    scene.camera.data.clip_end = 10000
    for name, position in [('front', (650, -850, 480)), ('rear', (-650, 850, 400))]:
        scene.camera.location = position
        look_at(scene.camera, (0, 0, 95))
        scene.render.filepath = str(ROOT / 'docs' / ('apc_cover_' + name + '.png'))
        bpy.ops.render.render(write_still=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(WORK / 'covered_apc.blend'))
    report = dict(triangles=len(faces), collision_triangles=collision_triangles,
        bounds=[np.min(points, axis=0).tolist(), np.max(points, axis=0).tolist()],
        material='accepted Hotrod matte canvas, opaque, vertex tint 0.65, specular disabled',
        alignment='same origin and +X forward as parked Marine APC', location='undecided')
    (ROOT / 'docs/APC_COVER.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
