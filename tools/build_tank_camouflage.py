"""Fit an original draped net to the Commonwealth tank in its parked pose."""
import json
import math
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_hitching_post import make_material
from build_old_rusty_car import export_nif

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/tank-camouflage'
BUILD = ROOT / 'build/tank-camouflage'
TEXTURES = ROOT / 'mod/textures/drivables/clutter'
PERSHING = '--pershing' in sys.argv
if PERSHING:
    WORK = ROOT / 'assets/work/pershing-camouflage'
    BUILD = ROOT / 'build/pershing-camouflage'
TANK_TEXTURE = 'pershing_d.dds' if PERSHING else 'fo4_tank_d.dds'


def mesh(name, vertices, faces, uv, material):
    data = bpy.data.meshes.new(name)
    data.from_pydata(vertices, [], faces)
    data.update()
    obj = bpy.data.objects.new(name, data)
    bpy.context.scene.collection.objects.link(obj)
    layer = data.uv_layers.new(name='UVMap')
    for loop in data.loops:
        layer.data[loop.index].uv = uv[loop.vertex_index]
    for face in data.polygons:
        face.use_smooth = True
    obj.data.materials.append(material)
    obj.nif_object.flags = 0x8000E
    return obj


def surface(tank):
    vertices, faces = [], []
    for item in tank:
        start = len(vertices)
        vertices.extend(item['vertices'])
        #the pershing's flexible aerials protrude through the net rather than supporting it
        faces.extend([[start + v for v in tri] for tri in item['triangles']
            if not PERSHING or max(item['vertices'][v][2] for v in tri) < 200])
    bvh = BVHTree.FromPolygons(vertices, faces, all_triangles=True)
    nx, ny = 85, 65
    u, v = np.meshgrid(np.linspace(0, 1, nx), np.linspace(0, 1, ny))
    #unequal skirts: the near front corner is pulled up over the track
    x = (-226 + 452 * u if PERSHING else -228 + 448 * u) + 5 * np.sin(v * 19 + .8) + 3 * np.sin(v * 43)
    y = (-127 + 254 * v if PERSHING else -144 + 287 * v) + 4 * np.sin(u * 21) + 3 * np.sin(u * 37)
    y += 12 * np.exp(-((u - .86) / .14) ** 2) * (1 - v) ** 4
    lower = np.zeros_like(x)
    for row in range(ny):
        for col in range(nx):
            high = 0
            #sample a small footprint so narrow rails cannot pass between grid points
            for dx, dy in ((0, 0), (-2, 0), (2, 0), (0, -2), (0, 2)):
                hit, _, _, _ = bvh.ray_cast(Vector((x[row, col] + dx, y[row, col] + dy, 350)), Vector((0, 0, -1)))
                if hit is not None:
                    high = max(high, hit.z)
            lower[row, col] = high + 4.5
    edge = 16 + 5 * np.sin(u * 26 + v * 9) + 7 * np.sin(u * 10 - v * 12) ** 2
    edge += 36 * np.exp(-((u - .82) / .17) ** 2) * (1 - v) ** 8
    z = np.maximum(lower, 205.)
    boundary = np.zeros_like(z, dtype=bool)
    boundary[[0, -1], :] = True
    boundary[:, [0, -1]] = True
    #a membrane under gravity rests on the sampled tank instead of shrinkwrapping each recess
    for _ in range(3500):
        z[boundary] = np.maximum(edge[boundary], lower[boundary])
        relaxed = (z[:-2, 1:-1] + z[2:, 1:-1] + z[1:-1, :-2] + z[1:-1, 2:]) / 4 - .055
        z[1:-1, 1:-1] = np.maximum(relaxed, lower[1:-1, 1:-1])
    slack = np.clip((z - lower) / 10, 0, 1)
    z += slack * (1.8 * np.sin(x * .19 + y * .038) + .9 * np.sin(y * .22 - x * .032))
    points = np.dstack((x, y, z))
    triangles = []
    for row in range(ny - 1):
        for col in range(nx - 1):
            a = row * nx + col
            triangles.extend(((a, a + 1, a + nx + 1), (a, a + nx + 1, a + nx)))
    outline = list(range(nx)) + [row * nx + nx - 1 for row in range(1, ny)]
    outline += list(range((ny - 1) * nx + nx - 2, (ny - 1) * nx - 1, -1))
    outline += [row * nx for row in range(ny - 2, 0, -1)]
    return points.reshape(-1, 3).tolist(), triangles, list(zip(u.flat, v.flat)), outline, bvh


def border(points, indices, material):
    curve = bpy.data.curves.new('Net edge cord', 'CURVE')
    curve.dimensions = '3D'
    curve.resolution_u = 1
    curve.bevel_depth = .48
    curve.bevel_resolution = 1
    for begin, end in ((0, 92), (95, 203), (205, len(indices))):
        spline = curve.splines.new('POLY')
        selected = indices[begin:end:2]
        spline.points.add(len(selected) - 1)
        for p, index in zip(spline.points, selected):
            x, y, z = points[index]
            p.co = (x, y, z + .15, 1)
    obj = bpy.data.objects.new('CamouflageEdgeCord', curve)
    bpy.context.scene.collection.objects.link(obj)
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.convert(target='MESH')
    obj = bpy.context.object
    for old in list(obj.data.uv_layers):
        obj.data.uv_layers.remove(old)
    layer = obj.data.uv_layers.new(name='UVMap')
    for loop in layer.data:
        loop.uv = (.13, .27)
    for face in obj.data.polygons:
        face.use_smooth = True
    obj.data.materials.append(material)
    obj.nif_object.flags = 0x8000E
    return obj


def preview_material(material, diffuse, normal=None, alpha=False):
    nodes, links = material.node_tree.nodes, material.node_tree.links
    nodes.clear()
    shader = nodes.new('ShaderNodeBsdfPrincipled')
    shader.inputs['Roughness'].default_value = .95
    shader.inputs['Specular IOR Level'].default_value = 0
    tex = nodes.new('ShaderNodeTexImage')
    tex.image = bpy.data.images.load(str(diffuse), check_existing=True)
    links.new(tex.outputs['Color'], shader.inputs['Base Color'])
    if alpha:
        cut = nodes.new('ShaderNodeMath')
        cut.operation = 'GREATER_THAN'
        cut.inputs[1].default_value = .5
        links.new(tex.outputs['Alpha'], cut.inputs[0])
        links.new(cut.outputs[0], shader.inputs['Alpha'])
        material.use_backface_culling = False
    if normal:
        tex = nodes.new('ShaderNodeTexImage')
        tex.image = bpy.data.images.load(str(normal), check_existing=True)
        tex.image.colorspace_settings.name = 'Non-Color'
        normal_node = nodes.new('ShaderNodeNormalMap')
        links.new(tex.outputs['Color'], normal_node.inputs['Color'])
        links.new(normal_node.outputs[0], shader.inputs['Normal'])
    output = nodes.new('ShaderNodeOutputMaterial')
    links.new(shader.outputs[0], output.inputs['Surface'])


def render(objects):
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.samples = 40
    scene.cycles.use_denoising = True
    scene.render.resolution_x = 1400
    scene.render.resolution_y = 1000
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'PNG'
    scene.world.use_nodes = True
    scene.world.node_tree.nodes['Background'].inputs['Color'].default_value = (.48, .55, .65, 1)
    scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value = .55
    scene.view_settings.view_transform = 'AgX'
    scene.view_settings.look = 'AgX - Medium High Contrast'
    bpy.ops.mesh.primitive_plane_add(size=200000, location=(0, 0, -.5))
    ground = bpy.context.object
    ground.name = 'PreviewGround'
    material = bpy.data.materials.new('Dusty ground — preview only')
    material.use_nodes = True
    shader = material.node_tree.nodes.get('Principled BSDF')
    shader.inputs['Base Color'].default_value = (.21, .17, .115, 1)
    shader.inputs['Roughness'].default_value = 1
    ground.data.materials.append(material)
    bpy.ops.object.light_add(type='SUN')
    sun = bpy.context.object
    sun.name = 'PreviewSun'
    sun.rotation_euler = (.45, -.55, -.4)
    sun.data.energy = 2.0
    sun.data.angle = .1
    bpy.ops.object.camera_add()
    camera = bpy.context.object
    camera.name = 'PreviewCamera'
    scene.camera = camera
    camera.data.type = 'ORTHO'
    camera.data.ortho_scale = 665
    camera.data.clip_end = 10000
    views = [('front', (640, -800, 430), (15, 0, 77)),
        ('rear', (-680, 710, 380), (0, 0, 80)),
        ('detail', (250, -450, 350), (25, -35, 105))]
    for name, location, target in views:
        camera.location = location
        camera.rotation_euler = (Vector(target) - camera.location).to_track_quat('-Z', 'Y').to_euler()
        camera.data.ortho_scale = 330 if name == 'detail' else 665
        scene.render.filepath = str(WORK / (name + '.png'))
        bpy.ops.render.render(write_still=True)
    camera.location = views[0][1]
    camera.rotation_euler = (Vector(views[0][2]) - camera.location).to_track_quat('-Z', 'Y').to_euler()
    camera.data.ortho_scale = 665
    for obj in objects:
        obj.hide_render = True
    scene.render.filepath = str(WORK / 'net_only.png')
    bpy.ops.render.render(write_still=True)
    for obj in objects:
        obj.hide_render = False
    bpy.ops.wm.save_as_mainfile(filepath=str(WORK / ('pershing_camouflage.blend' if PERSHING else 'tank_camouflage.blend')))


def main():
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete(use_global=False)
    scene = bpy.context.scene
    scene.niftools_scene.game = 'FALLOUT_NV'
    scene.niftools_scene.scale_correction = 1.0
    tank = json.loads((BUILD / 'tank_geometry.json').read_text())
    points, faces, uv, outline, bvh = surface(tank)
    material = make_material(str(TEXTURES / 'tank_camouflage_d.dds'), str(TEXTURES / 'tank_camouflage_n.dds'))
    material.name = 'Dusty desert camouflage net'
    material.nif_shader.specular = False
    net = mesh('CamouflageNet', points, faces, uv, material)
    if PERSHING:
        #split normals where the skirt bends over the track edge
        net.data.set_sharp_from_angle(angle=math.radians(60))
    #unwrap the steep skirts so their holes do not stretch into long vertical slots
    bpy.context.view_layer.objects.active = net
    net.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.unwrap(method='ANGLE_BASED', margin=.008)
    bpy.ops.object.mode_set(mode='OBJECT')
    cord_material = material.copy()
    cord_material.name = 'Dusty net edge cord'
    cord = border(points, outline, cord_material)
    root = bpy.data.objects.new('DrvTankCamouflageNet', None)
    scene.collection.objects.link(root)
    root.nif_object.nodetype = 'BSFadeNode'
    net.parent = cord.parent = root
    export_nif(str(BUILD / 'tank_camouflage_raw.nif'), [root, net, cord])
    preview_material(material, TEXTURES / 'tank_camouflage_d.dds', alpha=True)
    preview_material(cord_material, TEXTURES / 'tank_camouflage_d.dds')
    tank_material = bpy.data.materials.new('Existing Commonwealth tank — preview only')
    tank_material.use_nodes = True
    preview_material(tank_material, ROOT / 'mod/textures/drivables' / TANK_TEXTURE)
    objects = [mesh(item['name'], item['vertices'], item['triangles'], item['uv'], tank_material) for item in tank]
    report = {'net_triangles': len(faces),
        'cord_triangles': sum(len(p.vertices) - 2 for p in cord.data.polygons),
        'net_bounds': [np.min(points, axis=0).tolist(), np.max(points, axis=0).tolist()],
        'alignment': 'same origin, scale and +X forward as the ' + ('Pershing' if PERSHING else 'Commonwealth Tank') + '; parked neutral turret only',
        'fit': 'sampled tank surface plus 4.5 units; gravity-relaxed membrane with asymmetric skirts',
        'preview': 'offline Blender render using shipped diffuse and alpha cutoff; in-game lighting not tested'}
    (WORK / 'build_report.json').write_text(json.dumps(report, indent=2) + '\n', newline='\n')
    render(objects)
    print(json.dumps(report))


if __name__ == '__main__':
    main()
