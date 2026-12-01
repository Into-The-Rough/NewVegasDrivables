import bpy,json,math
from pathlib import Path
from mathutils import Vector
root=Path(__file__).resolve().parents[1]/'build/smallplane'
assets=json.loads((root/'render_geometry.json').read_text())
bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
scene=bpy.context.scene
scene.render.engine='CYCLES';scene.cycles.samples=32
scene.render.resolution_x=960;scene.render.resolution_y=720;scene.render.resolution_percentage=100
scene.world.color=(0.5,0.5,0.5)
scene.view_settings.view_transform='Standard'
bpy.ops.object.camera_add();camera=bpy.context.object;scene.camera=camera
camera.data.type='ORTHO';camera.data.ortho_scale=5.3
lights=[]
for loc,power,size in [((3,-4,7),1100,5),((-4,1,5),900,4),((2,5,4),900,4)]:
 bpy.ops.object.light_add(type='AREA',location=loc);light=bpy.context.object
 light.data.energy=power;light.data.shape='DISK';light.data.size=size
 light.rotation_euler=(Vector((0,0,0))-light.location).to_track_quat('-Z','Y').to_euler()
for asset in assets:
 verts=[v for mesh in asset['meshes'] for v in mesh['vertices']]
 lo=Vector(tuple(min(v[i] for v in verts) for i in range(3)));hi=Vector(tuple(max(v[i] for v in verts) for i in range(3)))
 center=(lo+hi)/2;scale=4/max(hi-lo)
 objects=[]
 for mesh in asset['meshes']:
  data=bpy.data.meshes.new(mesh['name']);data.from_pydata([(Vector(v)-center)*scale for v in mesh['vertices']],[],mesh['triangles']);data.update()
  obj=bpy.data.objects.new(mesh['name'],data);scene.collection.objects.link(obj);objects.append(obj)
  if mesh['uv']:
   uv=data.uv_layers.new(name='UVMap')
   for poly in data.polygons:
    for idx in poly.loop_indices:uv.data[idx].uv=mesh['uv'][data.loops[idx].vertex_index]
  mat=bpy.data.materials.new(mesh['name']);mat.use_nodes=True
  bs=mat.node_tree.nodes.get('Principled BSDF');bs.inputs['Roughness'].default_value=.82
  if mesh['texture']:
   tex=mat.node_tree.nodes.new('ShaderNodeTexImage');tex.image=bpy.data.images.load(str(root/mesh['texture'].replace('\\','/')))
   mat.node_tree.links.new(tex.outputs['Color'],bs.inputs['Base Color'])
   if mesh.get('alpha'):mat.node_tree.links.new(tex.outputs['Alpha'],bs.inputs['Alpha'])
  obj.data.materials.append(mat)
 for angle,loc in [('front',(5,-7,4)),('rear',(-5,7,3)),('side',(8,0,0.8)),('under',(4,-6,-4)),('top',(0,0,8))]:
  camera.location=loc;camera.rotation_euler=(-camera.location).to_track_quat('-Z','Y').to_euler()
  scene.render.filepath=str(root/(asset['name']+'_'+angle+'.png'));bpy.ops.render.render(write_still=True)
 for obj in objects:bpy.data.objects.remove(obj,do_unlink=True)
