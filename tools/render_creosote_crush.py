"""Render the baked branch poses and Old Rusty as a scale reference in Blender."""
import json
from pathlib import Path
import bpy
from mathutils import Vector

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'build/creosote_crush_trial'
bpy.ops.wm.read_factory_settings(use_empty=True)
records=json.loads((WORK/'preview.json').read_text())
material=bpy.data.materials.new('Creosote');material.use_nodes=True
nodes,links=material.node_tree.nodes,material.node_tree.links
shader=nodes.get('Principled BSDF');shader.inputs['Roughness'].default_value=.95
texture=nodes.new('ShaderNodeTexImage');texture.image=bpy.data.images.load(str(WORK/'creosote.dds'))
links.new(texture.outputs['Color'],shader.inputs['Base Color']);links.new(texture.outputs['Alpha'],shader.inputs['Alpha'])
material.use_backface_culling=True
for i,amount in enumerate((0,1/3,1)):
    record=next(r for r in records if r['variant']=='sm' and abs(r['amount']-amount)<.001)
    mesh=bpy.data.meshes.new('branch sheets');mesh.from_pydata(record['vertices'],[],record['triangles']);mesh.update()
    uv=mesh.uv_layers.new()
    for polygon in mesh.polygons:
        polygon.use_smooth=True
        for index in polygon.loop_indices:
            u,v=record['uv'][mesh.loops[index].vertex_index];uv.data[index].uv=(u,1-v)
    mesh.normals_split_custom_set_from_vertices(record['normals']);mesh.materials.append(material)
    obj=bpy.data.objects.new(('Standing','Folding','Crushed')[i],mesh);bpy.context.collection.objects.link(obj);obj.location=(240*(i-1),0,0)
    curve=bpy.data.curves.new('label','FONT');curve.body=obj.name;curve.size=19;curve.align_x='CENTER'
    label=bpy.data.objects.new('label',curve);bpy.context.collection.objects.link(label);label.location=(obj.location.x,-135,1)
car=bpy.data.materials.new('Old Rusty body');car.diffuse_color=(.21,.17,.11,1)
if (WORK/'old_rusty.json').is_file():
    for record in json.loads((WORK/'old_rusty.json').read_text()):
        mesh=bpy.data.meshes.new(record['name']);mesh.from_pydata(record['vertices'],[],record['triangles']);mesh.update();mesh.materials.append(car)
        obj=bpy.data.objects.new(record['name'],mesh);bpy.context.collection.objects.link(obj);obj.location=(0,260,0)
bpy.ops.mesh.primitive_plane_add(size=2500)
ground=bpy.context.object;ground.name='Ground';ground.location.z=-.1
dirt=bpy.data.materials.new('Sand');dirt.diffuse_color=(.24,.205,.15,1);ground.data.materials.append(dirt)
scene=bpy.context.scene;scene.render.engine='CYCLES';scene.cycles.samples=32
scene.render.resolution_x=1600;scene.render.resolution_y=950;scene.render.resolution_percentage=100
scene.world=bpy.data.worlds.new('World');scene.world.color=(.3,.3,.3)
sun=bpy.data.lights.new('sun','SUN');sun.energy=3;sun.angle=.15
lamp=bpy.data.objects.new('sun',sun);scene.collection.objects.link(lamp);lamp.rotation_euler=(.4,-.4,-.6)
camera=bpy.data.objects.new('camera',bpy.data.cameras.new('camera'));scene.collection.objects.link(camera);scene.camera=camera
target=Vector((0,100,35));camera.location=target+Vector((160,-850,620));camera.rotation_euler=(target-camera.location).to_track_quat('-Z','Y').to_euler()
camera.data.type='ORTHO';camera.data.ortho_scale=870;camera.data.clip_end=10000
scene.render.filepath=str(WORK/'pose_preview.png');bpy.ops.render.render(write_still=True)
