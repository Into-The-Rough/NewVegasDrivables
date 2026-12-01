import argparse
import json
import sys
from pathlib import Path

import bpy
from mathutils import Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from dae_mesh import read_dae_scene
from build_jerry_can import make_material, create_collision, world_bounds, count_triangles, patch_texture_paths, render_preview, look_at


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument('--input', required=True)
	parser.add_argument('--textures', required=True)
	parser.add_argument('--work', required=True)
	parser.add_argument('--output', required=True)
	args = parser.parse_args(sys.argv[sys.argv.index('--') + 1:])
	work = Path(args.work)
	work.mkdir(parents=True, exist_ok=True)
	bpy.ops.object.select_all(action='SELECT')
	bpy.ops.object.delete(use_global=False)
	scene = bpy.context.scene
	scene.niftools_scene.game = 'FALLOUT_NV'
	scene.niftools_scene.scale_correction = 1.0
	geometries = read_dae_scene(args.input)
	points = [v for g in geometries for v in g['positions']]
	low = Vector(tuple(min(v[i] for v in points) for i in range(3)))
	high = Vector(tuple(max(v[i] for v in points) for i in range(3)))
	center = (low + high) * 0.5
	scale = 36.0 / (high.y - low.y)
	root = bpy.data.objects.new('DrvCarRepairTools', None)
	scene.collection.objects.link(root)
	root.nif_object.nodetype = 'BSFadeNode'
	renders = []
	texture_names = []
	for g in geometries:
		name = g['material']
		if name not in ('toolbox', 'metal', 'latch'):
			raise ValueError(f'unexpected source material {name}')
		#the dae node rotation cancels its y-up conversion; original vertices are z-up
		vertices = [((y - center.y) * scale, -(x - center.x) * scale, (z - low.z) * scale)
			for x, y, z in g['positions']]
		mesh = bpy.data.meshes.new('RepairTools_' + name)
		mesh.from_pydata(vertices, [], g['faces'])
		mesh.update()
		uv = mesh.uv_layers.new(name='UVMap')
		for loop, value in zip(uv.data, g['corner_uvs']):
			loop.uv = value
		for polygon in mesh.polygons:
			polygon.use_smooth = True
		mesh.normals_split_custom_set([Vector((y, -x, z)).normalized() for x, y, z in g['corner_normals']])
		obj = bpy.data.objects.new('RepairTools_' + name, mesh)
		scene.collection.objects.link(obj)
		obj.parent = root
		obj.nif_object.flags = 0x8000E
		diffuse = f'car_repair_tools_{name}_d.dds'
		normal = f'car_repair_tools_{name}_n.dds'
		material = make_material(str(Path(args.textures) / diffuse), str(Path(args.textures) / normal))
		material.name = 'RepairTools_' + name
		obj.data.materials.append(material)
		texture_names += [diffuse, normal]
		renders.append(obj)
	minimum, maximum = world_bounds(renders)
	collision = create_collision(minimum, maximum, root)
	collision.name = 'RepairToolsCollision'
	collision.data.name = 'RepairToolsCollisionMesh'
	collision.rigid_body.mass = collision.nif_collision.mass = 8.0
	bpy.ops.wm.save_as_mainfile(filepath=str(work / 'car_repair_tools_fallout_nv.blend'))
	result = bpy.ops.export_scene.nif(filepath=args.output, animation='GEOM_NIF', force_dds=True,
		optimise_materials=True, stripify=False, epsilon=0.0, scale_correction=1.0,
		use_visible=True, use_renderable=False, plugin_log_level='INFO')
	if 'FINISHED' not in result:
		raise RuntimeError(f'NIF export failed: {result}')
	patch_texture_paths(args.output, texture_names)
	render_preview(str(work / 'preview.png'), (minimum.z + maximum.z) * 0.5)
	#the latch is on the positive-y side; present it rather than the rear hinges
	for obj in scene.objects:
		if obj.type in ('LIGHT', 'CAMERA'):
			obj.location.y = -obj.location.y
			look_at(obj, (0, 0, (minimum.z + maximum.z) * 0.5))
	bpy.ops.render.render(write_still=True)
	for obj in scene.objects:
		if obj.type == 'MESH' and obj not in renders:
			obj.hide_render = True
	scene.render.engine = 'BLENDER_WORKBENCH'
	scene.render.film_transparent = True
	scene.render.resolution_x = scene.render.resolution_y = 512
	scene.display.shading.light = 'STUDIO'
	scene.display.shading.color_type = 'SINGLE'
	scene.display.shading.single_color = (1, 1, 1)
	scene.display.shading.show_shadows = True
	scene.display.shading.show_cavity = True
	scene.display.shading.cavity_type = 'BOTH'
	scene.display.shading.show_object_outline = True
	scene.display.shading.object_outline_color = (0, 0, 0)
	scene.view_settings.view_transform = 'Standard'
	scene.render.filepath = str(work / 'icon_render.png')
	bpy.ops.render.render(write_still=True)
	report = {'visual_bounds': [list(minimum), list(maximum)],
		'visual_triangles': sum(count_triangles(obj) for obj in renders),
		'collision_triangles': count_triangles(collision), 'scale': scale,
		'materials': [g['material'] for g in geometries], 'mass': 8.0}
	(work / 'build_report.json').write_text(json.dumps(report, indent=2) + '\n', newline='\n')
	print(json.dumps(report))


if __name__ == '__main__':
	main()
