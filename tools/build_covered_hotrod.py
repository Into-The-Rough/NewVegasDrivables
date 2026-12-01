import argparse
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_hitching_post import make_material, make_collision, world_bounds, count_triangles, render_preview


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument('--input', required=True)
	parser.add_argument('--textures', required=True)
	parser.add_argument('--work', required=True)
	parser.add_argument('--output', required=True)
	args = parser.parse_args(sys.argv[sys.argv.index('--') + 1:])
	work = Path(args.work)
	work.mkdir(parents=True, exist_ok=True)
	Path(args.output).parent.mkdir(parents=True, exist_ok=True)
	bpy.ops.object.select_all(action='SELECT')
	bpy.ops.object.delete(use_global=False)
	scene = bpy.context.scene
	scene.niftools_scene.game = 'FALLOUT_NV'
	scene.niftools_scene.scale_correction = 1.0
	bpy.ops.import_scene.fbx(filepath=args.input)
	meshes = [obj for obj in scene.objects if obj.type == 'MESH']
	assert len(meshes) == 1 and count_triangles(meshes[0]) == 374
	render = meshes[0]
	render.data.transform(render.matrix_world)
	render.parent = None
	render.matrix_world = Matrix.Identity(4)
	render.data.transform(Matrix.Rotation(-math.pi / 2, 4, 'Z'))
	low, high = world_bounds([render])
	center = (low + high) * .5
	size = Vector((270, 180, 120))
	for vertex in render.data.vertices:
		vertex.co = Vector(((vertex.co.x - center.x) * size.x / (high.x - low.x),
			(vertex.co.y - center.y) * size.y / (high.y - low.y),
			(vertex.co.z - low.z) * size.z / (high.z - low.z) - 8))
	render.data.normals_split_custom_set([(0, 0, 0)] * len(render.data.loops))
	render.data.update()
	render.name = 'CoveredHotrod'
	render.nif_object.flags = 0x8000E
	for face in render.data.polygons:
		face.use_smooth = True
	render.data.materials.clear()
	material = make_material(str(Path(args.textures) / 'covered_hotrod_d.dds'),
		str(Path(args.textures) / 'covered_hotrod_n.dds'))
	material.name = 'WeatheredCanvas'
	material.nif_shader.specular = False
	render.data.materials.append(material)
	root = bpy.data.objects.new('DrvCoveredHotrod', None)
	scene.collection.objects.link(root)
	root.nif_object.nodetype = 'BSFadeNode'
	render.parent = root
	collision, collision_triangles = make_collision(render, root)
	collision.name = 'CoveredHotrodCollision'
	minimum, maximum = world_bounds([render])
	result = bpy.ops.export_scene.nif(filepath=args.output, animation='GEOM_NIF', force_dds=True,
		optimise_materials=True, stripify=False, epsilon=0.0, scale_correction=1.0,
		use_visible=True, use_renderable=False, plugin_log_level='INFO')
	assert 'FINISHED' in result, result
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as N
	with open(args.output, 'rb') as stream:
		data = NifFormat.NifFile.from_stream(stream)
	tint = (.65, .65, .65, 1)
	for block in [item for root in data.roots for item in root.tree(unique=True)]:
		if isinstance(block, N.BSShaderTextureSet):
			for i, texture in enumerate(block.textures):
				name = str(texture).replace('\\', '/').split('/')[-1]
				if name: block.textures[i] = 'textures\\drivables\\clutter\\' + name
		elif isinstance(block, N.NiTriShape):
			block.data.has_vertex_colors = True
			block.data.reset_field('vertex_colors')
			for color in block.data.vertex_colors:
				color.r, color.g, color.b, color.a = tint
		elif isinstance(block, N.BSShaderPPLightingProperty):
			block.shader_flags_2.vertex_colors = True
			block.shader_flags.specular = False
			block.shader_flags.environment_mapping = False
			block.environment_map_scale = 0
		elif isinstance(block, N.NiMaterialProperty):
			#fnv still lights the exported specular colour when the shader flag is off
			block.specular_color.r = block.specular_color.g = block.specular_color.b = 0
			block.glossiness = 1
	data.validate()
	with open(args.output, 'wb') as stream:
		data.write(stream)
	#preview the same vertex tint without changing the source uv texture
	shader = next(node for node in material.node_tree.nodes if node.type == 'GROUP')
	diffuse = material.node_tree.nodes['Diffuse Map']
	multiply = material.node_tree.nodes.new('ShaderNodeMixRGB')
	multiply.blend_type = 'MULTIPLY'
	multiply.inputs[0].default_value = 1
	multiply.inputs[2].default_value = tint
	material.node_tree.links.new(diffuse.outputs['Color'], multiply.inputs[1])
	material.node_tree.links.new(multiply.outputs[0], shader.inputs['Diffuse Map'])
	preview_shader = material.node_tree.nodes.new('ShaderNodeBsdfPrincipled')
	preview_shader.inputs['Roughness'].default_value = .94
	preview_shader.inputs['Specular IOR Level'].default_value = 0
	material.node_tree.links.new(multiply.outputs[0], preview_shader.inputs['Base Color'])
	output = next(node for node in material.node_tree.nodes if node.type == 'OUTPUT_MATERIAL')
	material.node_tree.links.new(preview_shader.outputs[0], output.inputs['Surface'])
	bpy.ops.wm.save_as_mainfile(filepath=str(work / 'covered_hotrod.blend'))
	render_preview(str(work / 'preview.png'), minimum, maximum)
	report = dict(visual_triangles=count_triangles(render), collision_triangles=collision_triangles,
		bounds=[list(minimum), list(maximum)], vertex_tint=tint,
		source='covered-is-car.zip/source/Tent avto.fbx')
	(work / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
	print(json.dumps(report))


if __name__ == '__main__':
	main()
