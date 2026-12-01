"""Offline cockpit views from the authored pilot camera; run with Blender."""
import bpy
import json
from pathlib import Path
from mathutils import Vector

root = Path(__file__).resolve().parents[1]
assets = json.loads((root/'build/smallplane/render_geometry.json').read_text())
bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
scene = bpy.context.scene
scene.render.engine = 'CYCLES'
scene.cycles.samples = 24
scene.render.resolution_x = 1280
scene.render.resolution_y = 800
scene.render.resolution_percentage = 100
scene.view_settings.view_transform = 'Standard'
bpy.ops.object.camera_add(location=Vector((174, 23, 174))/70)
camera = bpy.context.object
scene.camera = camera
camera.data.lens = 19
camera.data.clip_start = .001
camera.rotation_euler = (Vector((230, 0, 163))/70-camera.location).to_track_quat('-Z', 'Y').to_euler()
bpy.ops.object.light_add(type='AREA', location=Vector((175, 10, 178))/70)
light = bpy.context.object
light.data.size = .3
light.rotation_euler = (Vector((195, 0, 150))/70-light.location).to_track_quat('-Z', 'Y').to_euler()
scene.world.use_nodes = True
background = scene.world.node_tree.nodes.get('Background')
for asset in assets:
    if not asset['name'].startswith('cockpit'): continue
    night = asset['name'].endswith('night')
    background.inputs['Color'].default_value = (.13, .17, .24, 1) if night else (.45, .53, .65, 1)
    background.inputs['Strength'].default_value = .1 if night else .75
    light.data.energy = .06 if night else 8
    objects = []
    for mesh in asset['meshes']:
        data = bpy.data.meshes.new(mesh['name'])
        data.from_pydata([Vector(v)/70 for v in mesh['vertices']], [], mesh['triangles'])
        data.update()
        obj = bpy.data.objects.new(mesh['name'], data)
        scene.collection.objects.link(obj)
        objects.append(obj)
        if mesh['uv']:
            uv = data.uv_layers.new(name='UVMap')
            for poly in data.polygons:
                for idx in poly.loop_indices: uv.data[idx].uv = mesh['uv'][data.loops[idx].vertex_index]
        mat = bpy.data.materials.new(mesh['name'])
        mat.use_nodes = True
        bs = mat.node_tree.nodes.get('Principled BSDF')
        bs.inputs['Roughness'].default_value = .8
        if mesh['texture']:
            tex = mat.node_tree.nodes.new('ShaderNodeTexImage')
            tex.image = bpy.data.images.load(str(root/'build/smallplane'/mesh['texture'].replace('\\', '/')))
            mat.node_tree.links.new(tex.outputs['Color'], bs.inputs['Base Color'])
            if mesh['emissive']:
                mat.node_tree.links.new(tex.outputs['Color'], bs.inputs['Emission Color'])
                bs.inputs['Emission Strength'].default_value = .6
            if mesh['alpha']: mat.node_tree.links.new(tex.outputs['Alpha'], bs.inputs['Alpha'])
        #cycles otherwise renders the outside-only donor shell from inside the cabin
        facing = mat.node_tree.nodes.new('ShaderNodeNewGeometry')
        clear = mat.node_tree.nodes.new('ShaderNodeBsdfTransparent')
        mix = mat.node_tree.nodes.new('ShaderNodeMixShader')
        mat.node_tree.links.new(facing.outputs['Backfacing'], mix.inputs[0])
        mat.node_tree.links.new(bs.outputs[0], mix.inputs[1])
        mat.node_tree.links.new(clear.outputs[0], mix.inputs[2])
        mat.node_tree.links.new(mix.outputs[0], mat.node_tree.nodes.get('Material Output').inputs['Surface'])
        obj.data.materials.append(mat)
    scene.render.filepath = str(root/'build/plane_navigation'/(asset['name']+'.png'))
    bpy.ops.render.render(write_still=True)
    for obj in objects: bpy.data.objects.remove(obj, do_unlink=True)
