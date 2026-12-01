"""Render the serialized bonnet asset, including its intermediate opening poses."""

import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Vector, Matrix

ROOT = Path(__file__).resolve().parents[1]
vehicle = sys.argv[sys.argv.index('--')+1] if '--' in sys.argv else 'highwayman'
rear_lights = vehicle.endswith('-rear-lights')
if rear_lights: vehicle=vehicle[:-12]
boot = vehicle in ('highwayman-boot','old-rusty-car-boot','hotrod-boot')
if boot: vehicle = vehicle[:-5]
bumpers = vehicle.endswith('-bumpers')
if bumpers: vehicle=vehicle[:-8]
assert vehicle in ('highwayman', 'corvega', 'old-rusty-car', 'patrol-car', 'patrol-car-door', 'truck-flatbed', 'death-car', 'hotrod', 'buggy-736', 'buggy','motor-chariot')
WORK = ROOT/f'assets/work/{vehicle}' if vehicle=='patrol-car-door' else ROOT/f'assets/work/{vehicle}-bonnet'
if bumpers: WORK=ROOT/f'assets/work/{vehicle}-bumpers'
if boot: WORK=ROOT/f'assets/work/{vehicle}-boot'
if rear_lights: WORK=ROOT/'assets/work/fleet-rear-lights'/vehicle.replace('-','_')
source = json.loads((WORK/'preview_geometry.json').read_text())
bpy.ops.wm.read_factory_settings(use_empty=True)
moving = []
for record in source['meshes']:
    mesh = bpy.data.meshes.new(record['name'])
    mesh.from_pydata(record['vertices'],[],record['triangles'])
    mesh.update()
    uv = mesh.uv_layers.new()
    for polygon in mesh.polygons:
        polygon.use_smooth = True
        for i in polygon.loop_indices:
            u,v = record['uv'][mesh.loops[i].vertex_index]
            uv.data[i].uv = (u,1-v)
    mesh.normals_split_custom_set_from_vertices(record['normals'])
    obj = bpy.data.objects.new(record['name'],mesh)
    bpy.context.collection.objects.link(obj)
    if record['moving']:
        moving.append(obj)
    material = bpy.data.materials.new(record['name'])
    material.use_nodes = True
    material.use_backface_culling = True
    nodes, links = material.node_tree.nodes, material.node_tree.links
    shader = nodes.get('Principled BSDF')
    shader.inputs['Roughness'].default_value = .72
    image = nodes.new('ShaderNodeTexImage')
    texture=ROOT/'mod'/record['texture']
    if not texture.is_file():texture=WORK/'preview_textures'/record['texture']
    if not texture.is_file() and vehicle=='patrol-car-door':
        texture=ROOT/'assets/work/patrol-car-bonnet/preview_textures'/record['texture']
    image.image = bpy.data.images.load(str(texture),check_existing=True)
    tint = nodes.new('ShaderNodeMixRGB')
    tint.blend_type = 'MULTIPLY'
    tint.inputs[0].default_value = 1
    tint.inputs[2].default_value = (*record['colour'],1)
    links.new(image.outputs['Color'],tint.inputs[1])
    links.new(tint.outputs[0],shader.inputs['Base Color'])
    if 'Glass' in record['name'] or record['name'].startswith('RearLampDead'):
        links.new(image.outputs['Alpha'],shader.inputs['Alpha'])
    mesh.materials.append(material)

scene = bpy.context.scene
scene.render.engine = 'BLENDER_EEVEE_NEXT' if (4,2,0) <= bpy.app.version < (5,0,0) else 'BLENDER_EEVEE'
scene.render.resolution_x,scene.render.resolution_y = 1400,1100
scene.render.resolution_percentage = 100
scene.render.image_settings.file_format = 'PNG'
scene.world = bpy.data.worlds.new('workshop')
scene.world.use_nodes = True
background = scene.world.node_tree.nodes['Background']
background.inputs['Color'].default_value = (.085,.105,.12,1)
background.inputs['Strength'].default_value = .8
scene.view_settings.view_transform = 'AgX'
for name,rotation,energy in [('key',(.35,-.6,-.5),3),('fill',(-.4,.7,2),2)]:
    light = bpy.data.lights.new(name,'SUN')
    light.energy,light.angle = energy,.3
    obj = bpy.data.objects.new(name,light)
    scene.collection.objects.link(obj)
    obj.rotation_euler = rotation
camera = bpy.data.objects.new('camera',bpy.data.cameras.new('camera'))
scene.collection.objects.link(camera)
scene.camera = camera
camera.data.type = 'ORTHO'
camera.data.clip_end = 5000


def render(name, angle, target, direction, span, removed=False):
    hinge = Vector(source['hinge'])
    transform = Matrix.Translation(hinge) @ Matrix.Rotation(-math.radians(angle),4,
        'Z' if vehicle=='patrol-car-door' else 'Y') @ Matrix.Translation(-hinge)
    for obj in moving:
        obj.matrix_world = transform
        obj.hide_render = removed
    target = Vector(target)
    if vehicle == 'corvega' and not rear_lights: target.x += 42
    camera.location = target+Vector(direction)
    camera.rotation_euler = (target-camera.location).to_track_quat('-Z','Y').to_euler()
    camera.data.ortho_scale = span
    scene.render.filepath = str(WORK/(name+'.png'))
    bpy.ops.render.render(write_still=True)


if rear_lights:
    for state in ('intact','left_broken','both_broken'):
        for obj in bpy.data.objects:
            if obj.name.startswith('RearLampDead'):
                obj.hide_render=state=='intact' or (state=='left_broken' and obj.name.startswith('RearLampDead1'))
        render(state,0,source['target'],(-320,-40,90),source['span'])
elif boot and vehicle=='hotrod':
    render('closed',0,(-85,0,65),(-280,-240,210),195)
    render('open',-60,(-80,0,80),(-280,-240,210),205)
    render('removed',0,(-85,0,60),(-160,-140,260),175,True)
    render('rear_low',0,(-85,0,60),(-400,-60,100),235)
    render('open_side',-60,(-70,0,75),(-50,-400,150),220)
    render('underside',-60,(-85,0,90),(-350,100,-30),150)
    render('fleet_view',0,(0,0,60),(-450,-350,250),370)
elif boot:
    render('closed',0,(-170,0,75),(-280,-240,240),270)
    render('open',-60,(-160,0,85),(-280,-240,240),300)
    render('removed',0,(-175,0,65),(-210,-160,300),250,True)
    render('rear_low',0,(-175,0,65),(-400,-75,100),320)
    render('open_side',-60,(-160,0,85),(-50,-400,150),320)
elif bumpers:
    moving=[]
    for part in json.loads((WORK/'bumper_parts.json').read_text()):
        objects=[obj for obj in bpy.data.objects if obj.name.startswith(part['stem'])]
        pivot=Vector(part['pivot']);side=-1 if part['node']=='BumperRear' else 1
        for state in ('intact','loose','removed'):
            for obj in objects:
                obj.hide_render=state=='removed'
                obj.matrix_world=(Matrix.Translation(pivot) @ Matrix.Rotation(side*.04,4,'Z') @ Matrix.Rotation(.10,4,'X') @ Matrix.Translation(-pivot)) if state=='loose' else Matrix.Identity(4)
            render(part['node']+'_'+state,0,part['center'],(side*350,-170,100),250 if vehicle=='death-car' else 350)
        for obj in objects:obj.hide_render=False;obj.matrix_world=Matrix.Identity(4)
elif vehicle in ('truck-flatbed','death-car','hotrod'):
    target=source['target'];span=source['span']
    render('closed',0,target,(240,-240,220),span)
    render('ajar',15,target,(240,-240,220),span)
    render('open',65,target,(240,-240,220),span*1.1)
    render('removed',0,target,(170,-160,290),span,True)
    render('removed_side',0,target,(10,-400,110),span*1.1,True)
    render('removed_front',0,target,(400,-50,110),span*1.1,True)
    render('underside',75,target,(300,180,140),span*1.2)
    render('fleet_view',0,(0,0,target[2]),(500,-500,370),800 if vehicle=='truck-flatbed' else 530)
elif vehicle=='patrol-car-door':
    render('closed',0,(0,0,80),(90,430,140),440)
    render('ajar',25,(5,20,75),(150,430,190),310)
    render('open',65,(5,20,75),(150,430,190),340)
    render('removed',0,(5,20,75),(150,430,190),310,True)
    render('open_rear',65,(5,20,75),(-170,430,190),340)
    render('opposite',0,(0,0,80),(90,-430,140),440)
    for obj in bpy.data.objects:
        if obj.type=='MESH' and obj not in moving:obj.hide_render=True
    render('door_only',0,(8,65,80),(90,430,70),170)
    render('door_inside',0,(8,65,80),(-90,-430,70),170)
elif vehicle in ('old-rusty-car','patrol-car'):
    render('closed',0,(110,0,75),(230,-230,240),265)
    render('ajar',15,(110,0,85),(240,-210,200),285)
    render('open',65,(90,0,100),(260,-240,220),300)
    render('removed',0,(110,0,65),(150,-140,270),230,True)
    render('underside',75,(85,0,100),(290,170,160),320)
    render('closed_front_low',0,(110,0,65),(400,-75,120),350)
    render('removed_front_low',0,(110,0,65),(400,-75,120),350,True)
    render('fleet_view',0,(-15,0,65),(430,-410,340),500)
    if vehicle=='patrol-car':
        render('driver_side',0,(0,0,80),(90,430,140),470)
        render('passenger_side',0,(0,0,80),(90,-430,140),470)
else:
    render('closed',0,(120,0,65),(230,-230,240),215)
    render('ajar',15,(120,0,72),(240,-210,200),220)
    render('open',65,(112,0,85),(260,-240,220),225)
    render('removed',0,(119,0,60),(150,-140,270),184,True)
    render('underside',75,(104,0,96),(290,170,160),240)
    render('fleet_view',0,(-25,0,60),(430,-410,340),540)
if vehicle == 'corvega':
    render('closed_front_low',0,(110,0,65),(400,-75,120),350)
    render('removed_front_low',0,(110,0,65),(400,-75,120),350,True)
    render('removed_rear_low',0,(-25,0,65),(-400,75,120),520,True)
    if '--compare-bay' in sys.argv:
        for obj in bpy.data.objects:
            if obj.type=='MESH' and (obj.name.startswith('CorvegaBay') or obj.name=='CorvegaInnerFrontShell'):
                obj.hide_render=True
        render('front_without_bay',0,(110,0,65),(400,-75,120),350)
        for obj in bpy.data.objects:
            if obj.type=='MESH' and (obj.name.startswith('CorvegaBay') or obj.name=='CorvegaInnerFrontShell'):
                obj.hide_render=False
bpy.ops.wm.save_as_mainfile(filepath=str(WORK/f'{vehicle}_bonnet_preview.blend'))
print('BONNET_PREVIEWS_COMPLETE',WORK)
