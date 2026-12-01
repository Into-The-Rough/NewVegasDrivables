"""Render the serialized FNV geometry and a representative animated track pose."""
import json
import math
import sys
from pathlib import Path
import bpy
from mathutils import Vector
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_old_rusty_car import configure_preview
WORK=ROOT/'assets/work/marine-apc'
bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
material=bpy.data.materials.new('MarineAPC');material.use_nodes=True
nodes=material.node_tree.nodes;links=material.node_tree.links;bsdf=nodes.get('Principled BSDF')
bsdf.inputs['Roughness'].default_value=.76
image=nodes.new('ShaderNodeTexImage');image.image=bpy.data.images.load(str(WORK/'textures_png/marine_apc_d.png'))
links.new(image.outputs['Color'],bsdf.inputs['Base Color'])
for part in json.loads((WORK/'preview_geometry.json').read_text()):
    mesh=bpy.data.meshes.new(part['name']);mesh.from_pydata(part['vertices'],[],part['triangles']);mesh.update()
    uv=mesh.uv_layers.new(name='UVMap')
    for face in mesh.polygons:
        for i in face.loop_indices:
            u,v=part['uvs'][mesh.loops[i].vertex_index];uv.data[i].uv=(u,1-v)
    obj=bpy.data.objects.new(part['name'],mesh);bpy.context.collection.objects.link(obj);mesh.materials.append(material)
report=json.loads((WORK/'build_report.json').read_text());low=Vector(report['game_bounds']['minimum']);high=Vector(report['game_bounds']['maximum'])
ground=configure_preview(low,high,str(WORK/'preview.png'))
scene=bpy.context.scene
scene.world.node_tree.nodes['Background'].inputs['Color'].default_value=(.45,.45,.45,1)
scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value=.8
for light in bpy.data.lights:light.energy*=35
scene.render.resolution_x=1200;scene.render.resolution_y=900;scene.render.resolution_percentage=100
scene.camera.location=(650,800,580);target=Vector((0,0,100));scene.camera.rotation_euler=(target-scene.camera.location).to_track_quat('-Z','Y').to_euler();scene.camera.data.ortho_scale=690
scene.render.filepath=str(WORK/'preview.png');bpy.ops.render.render(write_still=True)
scene.camera.location=(-650,-800,480);scene.camera.rotation_euler=(target-scene.camera.location).to_track_quat('-Z','Y').to_euler();scene.render.filepath=str(WORK/'rear_preview.png');bpy.ops.render.render(write_still=True)
for part in json.loads((WORK/'controls_geometry.json').read_text()):
    obj=bpy.data.objects.get(part['name'])
    if obj is not None:
        for v,point in zip(obj.data.vertices,part['vertices']):v.co=point
scene.camera.location=(520,800,260);scene.camera.rotation_euler=(target-scene.camera.location).to_track_quat('-Z','Y').to_euler();scene.render.filepath=str(WORK/'controls_preview.png');bpy.ops.render.render(write_still=True)
if (WORK/'ramp_open_geometry.json').exists():
    for part in json.loads((WORK/'ramp_open_geometry.json').read_text()):
        obj=bpy.data.objects.get(part['name'])
        if obj is not None:
            for v,point in zip(obj.data.vertices,part['vertices']):v.co=point
    for name,location,target,scale in (('ramp_preview',(-650,-480,330),(-120,0,100),640),
            ('ramp_inside_preview',(-525,0,175),(-20,0,105),330)):
        scene.camera.location=location;scene.camera.rotation_euler=(Vector(target)-scene.camera.location).to_track_quat('-Z','Y').to_euler()
        scene.camera.data.ortho_scale=scale;scene.render.filepath=str(WORK/(name+'.png'));bpy.ops.render.render(write_still=True)
bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'marine_apc.blend'))
