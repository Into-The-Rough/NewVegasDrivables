"""Offline material studies on the production arena geometry; no game assets are modified."""
from pathlib import Path
import json
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, str(Path(__file__).parent))
from repconn_arena_geometry import Circuit, geometry

work = Path(sys.argv[sys.argv.index('--')+1])
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = 'CYCLES'
scene.cycles.samples = 24
scene.cycles.use_denoising = True
scene.render.resolution_x = 1600
scene.render.resolution_y = 1000
scene.render.resolution_percentage = 100
scene.render.image_settings.file_format = 'PNG'
scene.view_settings.view_transform = 'AgX'
scene.world = bpy.data.worlds.new('Preview daylight')
scene.world.use_nodes = True
scene.world.node_tree.nodes['Background'].inputs[0].default_value = (.48,.57,.67,1)
scene.world.node_tree.nodes['Background'].inputs[1].default_value = .45
bpy.ops.object.light_add(type='SUN', location=(0,0,200))
sun = bpy.context.object
sun.rotation_euler = (.45,-.35,-.6)
sun.data.energy = 2.6
sun.data.angle = .10

objects = {}
circuit = Circuit()
shipped = '--shipped' in sys.argv
if shipped:
    rows = json.loads((work/'render-mesh.json').read_text())
    meshes = {row['name']: (row['vertices'], row['triangles'], [(u, 1-v) for u, v in row['uv']]) for row in rows}
else:
    meshes = geometry(circuit)
for name, (verts, faces, uv) in meshes.items():
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([[v/70 for v in p] for p in verts], [], faces)
    mesh.update()
    coords = mesh.uv_layers.new(name='UVMap')
    for polygon in mesh.polygons:
        for loop in polygon.loop_indices:
            coords.data[loop].uv = uv[mesh.loops[loop].vertex_index]
    obj = bpy.data.objects.new(name, mesh)
    scene.collection.objects.link(obj)
    objects[name] = obj


def node(material, kind):
    return material.node_tree.nodes.new(kind)


def link(material, out, into):
    material.node_tree.links.new(out, into)


def material(name, texture=None, scale=.24, tint=None, weather=0, metal=0, current=False):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get('Principled BSDF')
    bsdf.inputs['Roughness'].default_value = .9 if not metal else .68
    bsdf.inputs['Metallic'].default_value = metal
    coord = node(mat, 'ShaderNodeTexCoord')
    mapping = node(mat, 'ShaderNodeVectorMath')
    mapping.operation = 'SCALE'
    mapping.inputs[3].default_value = scale
    link(mat, coord.outputs['Object'], mapping.inputs[0])
    noise = node(mat, 'ShaderNodeTexNoise')
    noise.inputs['Scale'].default_value = 2.3
    noise.inputs['Detail'].default_value = 5
    link(mat, mapping.outputs[0], noise.inputs['Vector'])
    if texture:
        tex = node(mat, 'ShaderNodeTexImage')
        tex.image = bpy.data.images.load(str(work/(texture+'.png')), check_existing=True)
        tex.projection = 'FLAT' if current or texture.startswith('current_sign') else 'BOX'
        tex.projection_blend = .15
        link(mat, coord.outputs['UV'] if current or texture.startswith('current_sign') else mapping.outputs[0], tex.inputs['Vector'])
        colour = tex.outputs['Color']
    else:
        rgb = node(mat, 'ShaderNodeRGB')
        rgb.outputs[0].default_value = tint or (.2,.2,.2,1)
        colour = rgb.outputs[0]
    if weather:
        mix = node(mat, 'ShaderNodeMixRGB')
        mix.blend_type = 'MULTIPLY'
        mix.inputs[0].default_value = weather
        link(mat, colour, mix.inputs[1])
        link(mat, noise.outputs['Fac'], mix.inputs[2])
        colour = mix.outputs[0]
    if tint and texture:
        mix = node(mat, 'ShaderNodeMixRGB')
        mix.blend_type = 'MULTIPLY'
        mix.inputs[0].default_value = 1
        mix.inputs[2].default_value = tint
        link(mat, colour, mix.inputs[1])
        colour = mix.outputs[0]
    link(mat, colour, bsdf.inputs['Base Color'])
    if not current and not texture == 'current_sign':
        bump = node(mat, 'ShaderNodeBump')
        bump.inputs['Strength'].default_value = .28
        bump.inputs['Distance'].default_value = .018
        link(mat, colour, bump.inputs['Height'])
        link(mat, bump.outputs['Normal'], bsdf.inputs['Normal'])
    return mat


def apply(obj, mat):
    obj.data.materials.clear()
    obj.data.materials.append(mat)


bpy.ops.mesh.primitive_plane_add(size=2400, location=(0,0,-185/70))
floor = bpy.context.object
floor.name = 'Preview ground'
apply(floor, material('Preview sand', scale=.2, tint=(.27,.205,.125,1), weather=.28))
bpy.ops.object.camera_add()
camera = bpy.context.object
camera.data.clip_end = 3000
scene.camera = camera


def look_at(position, target, lens=40, ortho=None):
    camera.location = position
    camera.rotation_euler = (Vector(target)-camera.location).to_track_quat('-Z','Y').to_euler()
    camera.data.type = 'ORTHO' if ortho else 'PERSP'
    camera.data.lens = lens
    if ortho:
        camera.data.ortho_scale = ortho


def treatment(key):
    if key == 'shipped':
        for name, obj in objects.items():
            name = name.rstrip('0123456789')
            mat = material('Shipped '+name, name, current=True)
            normal = node(mat, 'ShaderNodeTexImage')
            normal.image = bpy.data.images.load(str(work/(name+'_n.png')), check_existing=True)
            normal.image.colorspace_settings.name = 'Non-Color'
            mapping = node(mat, 'ShaderNodeNormalMap')
            link(mat, normal.outputs['Color'], mapping.inputs['Color'])
            link(mat, mapping.outputs['Normal'], mat.node_tree.nodes['Principled BSDF'].inputs['Normal'])
            apply(obj, mat)
        return
    if key == 'current':
        for name, obj in objects.items():
            apply(obj, material('Current '+name, 'current_'+name, current=True))
        return
    rough = key == 'reclaimed'
    repconn = key == 'repconn'
    apply(objects['asphalt'], material('Wasteland asphalt', 'asphaltwasteland01' if rough else 'asphaltwasteland02',
                                     scale=.27 if rough else .22, weather=.22 if rough else .1))
    concrete = material('Weathered concrete', 'concrete_face', scale=.24, weather=.32 if rough else .18,
                        tint=(.90,.81,.64,1) if rough else (1,.95,.84,1))
    if repconn:
        nodes = concrete.node_tree.nodes
        bsdf = nodes.get('Principled BSDF')
        old = bsdf.inputs['Base Color'].links[0].from_socket
        coord = node(concrete, 'ShaderNodeTexCoord')
        sep = node(concrete, 'ShaderNodeSeparateXYZ')
        link(concrete, coord.outputs['UV'], sep.inputs[0])
        band = node(concrete, 'ShaderNodeMath'); band.operation = 'GREATER_THAN'; band.inputs[1].default_value = .56
        link(concrete, sep.outputs['Y'], band.inputs[0])
        noise = node(concrete, 'ShaderNodeTexNoise'); noise.inputs['Scale'].default_value = 10
        link(concrete, coord.outputs['Object'], noise.inputs['Vector'])
        worn = node(concrete, 'ShaderNodeMath'); worn.operation = 'GREATER_THAN'; worn.inputs[1].default_value = .43
        link(concrete, noise.outputs['Fac'], worn.inputs[0])
        mask = node(concrete, 'ShaderNodeMath'); mask.operation = 'MULTIPLY'
        link(concrete, band.outputs[0], mask.inputs[0]); link(concrete, worn.outputs[0], mask.inputs[1])
        mix = node(concrete, 'ShaderNodeMixRGB')
        link(concrete, mask.outputs[0], mix.inputs[0]); link(concrete, old, mix.inputs[1])
        mix.inputs[2].default_value = (.115,.23,.19,1)
        link(concrete, mix.outputs[0], bsdf.inputs['Base Color'])
    apply(objects['wall'], concrete)
    apply(objects['stands'], material('Concrete seating', 'concrete_face', scale=.25, weather=.25))
    apply(objects['steel'], material('Weathered guardrail steel', 'guardrail_face', scale=.45,
                                    tint=(.72,.48,.28,1) if rough else (.7,.73,.72,1), weather=.32, metal=.4))
    apply(objects['sign'], material('Retained REPCONN sign', 'current_sign', weather=.3 if rough else .14))
    paint = material('Faded markings', tint=(.68,.52,.21,1) if repconn else (.64,.6,.45,1), weather=.52 if rough else .3)
    apply(objects['paint'], paint)


for key in (('shipped',) if shipped else ('current','mojave','repconn','reclaimed')):
    treatment(key)
    for view in ('track','bridge','overview'):
        if view == 'overview':
            look_at((221,-350,307), (10,0,7), ortho=305)
        elif view == 'bridge':
            look_at((48,-67,48), (3,3,16), lens=42)
        else:
            #the same elevated trackside view exposes asphalt, inner faces and rails
            p = circuit.at(circuit.length*.19)/70
            target = circuit.at(circuit.length*.22)/70
            look_at(p+Vector((18,-24,20)), target+Vector((0,0,1)), lens=43)
        scene.render.filepath = str(work/(key+'-'+view+'.png'))
        bpy.ops.render.render(write_still=True)
        print('Rendered', key, view, flush=True)
