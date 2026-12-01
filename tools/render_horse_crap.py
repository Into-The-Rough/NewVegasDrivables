"""Headless Blender review of the new tail pose and exported manure geometry."""

import json
from pathlib import Path

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/horse_crap'


def camera_at(position, target, size):
    bpy.ops.object.camera_add(location=position)
    camera = bpy.context.object
    camera.rotation_euler = (Vector(target)-camera.location).to_track_quat('-Z','Y').to_euler()
    camera.data.type = 'ORTHO'
    camera.data.ortho_scale = size
    bpy.context.scene.camera = camera


def lighting():
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.samples = 24
    scene.render.resolution_x = 1000
    scene.render.resolution_y = 760
    scene.render.resolution_percentage = 100
    scene.world.color = (.3,.3,.3)
    bpy.ops.object.light_add(type='SUN',location=(0,0,250))
    bpy.context.object.data.energy = 2
    bpy.context.object.rotation_euler = (.4,-.7,-.4)
    bpy.ops.mesh.primitive_plane_add(size=1600, location=(0,0,-1))
    floor = bpy.context.object
    material = bpy.data.materials.new('Ground')
    material.diffuse_color = (.15,.17,.17,1)
    floor.data.materials.append(material)


horse = next(o for o in bpy.context.scene.objects if o.type=='ARMATURE' and 'CG' in o.data.bones)
bpy.ops.object.select_all(action='DESELECT')
horse.select_set(True)
bpy.context.view_layer.objects.active = horse
if horse.animation_data: horse.animation_data.action = None
bpy.ops.import_scene.kf(filepath=str(WORK/'preview.kf'), files=[{'name':'preview.kf'}], scale_correction=1)
lighting()
camera_at((300,-230,175), (0,-8,80), 245)
for name, frame in [('tail_rest',1),('tail_hold',55)]:
    bpy.context.scene.frame_set(frame)
    bpy.context.scene.render.filepath = str(WORK/f'{name}.png')
    bpy.ops.render.render(write_still=True)

bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
data = json.loads((WORK/'manure_mesh.json').read_text())
mesh = bpy.data.meshes.new('Manure')
mesh.from_pydata(data['vertices'], [], data['triangles'])
mesh.update()
obj = bpy.data.objects.new('Manure',mesh)
bpy.context.collection.objects.link(obj)
obj.location.z = 3.8
uv = mesh.uv_layers.new()
for face in mesh.polygons:
    face.use_smooth = True
    for index in face.loop_indices:
        u,v = data['uvs'][mesh.loops[index].vertex_index]
        uv.data[index].uv = (u,1-v)
material = bpy.data.materials.new('Manure Material')
material.use_nodes = True
shader = material.node_tree.nodes.get('Principled BSDF')
shader.inputs['Roughness'].default_value = .9
texture = material.node_tree.nodes.new('ShaderNodeTexImage')
texture.image = bpy.data.images.load(str(ROOT/'mod/textures/drivables/hap_horse/manure.dds'))
material.node_tree.links.new(texture.outputs['Color'],shader.inputs['Base Color'])
obj.data.materials.append(material)
lighting()
camera_at((38,-45,45),(0,0,3),44)
bpy.context.scene.render.filepath = str(WORK/'manure.png')
bpy.ops.render.render(write_still=True)
