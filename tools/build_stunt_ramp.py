import argparse
import json
import os
import sys

import bpy
from mathutils import Matrix, Vector

from bl_ext.user_default.io_scene_niftools.modules.nif_import.property.node_wrapper import create_shader_group


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--report", required=True)
	return parser.parse_args(values)


def select_only(objects, active):
	bpy.ops.object.select_all(action="DESELECT")
	for obj in objects:
		obj.select_set(True)
	bpy.context.view_layer.objects.active = active


def world_bounds(objects):
	points = [obj.matrix_world @ vertex.co for obj in objects for vertex in obj.data.vertices]
	return (
		Vector(tuple(min(point[axis] for point in points) for axis in range(3))),
		Vector(tuple(max(point[axis] for point in points) for axis in range(3))),
	)


def count_triangles(obj):
	obj.data.calc_loop_triangles()
	return len(obj.data.loop_triangles)


def make_material(name, diffuse_path, normal_path):
	material = bpy.data.materials.new(name)
	material.use_nodes = True
	material.use_backface_culling = True
	nodes = material.node_tree.nodes
	links = material.node_tree.links
	nodes.clear()

	output = nodes.new("ShaderNodeOutputMaterial")
	shader = nodes.new("ShaderNodeGroup")
	shader.node_tree = create_shader_group("BSShaderPPLightingProperty")
	shader.inputs["Glossiness"].default_value = 8.0
	links.new(shader.outputs["Shader"], output.inputs["Surface"])

	diffuse_image = bpy.data.images.load(diffuse_path, check_existing=False)
	diffuse_image.colorspace_settings.name = "sRGB"
	diffuse = nodes.new("ShaderNodeTexImage")
	diffuse.name = "Diffuse Map"
	diffuse.label = "Diffuse Map"
	diffuse.image = diffuse_image
	links.new(diffuse.outputs["Color"], shader.inputs["Diffuse Map"])

	normal_image = bpy.data.images.load(normal_path, check_existing=True)
	normal_image.colorspace_settings.name = "Non-Color"
	normal = nodes.new("ShaderNodeTexImage")
	normal.name = "Normal Map"
	normal.label = "Normal Map"
	normal.image = normal_image
	links.new(normal.outputs["Color"], shader.inputs["Normal Map"])
	links.new(normal.outputs["Alpha"], shader.inputs["Gloss Map"])

	material.nif_shader.bs_shadertype = "BSShaderPPLightingProperty"
	material.nif_shader.specular = False
	material.nif_shader.multiple_textures = False
	material.nif_shader.remappable_textures = True
	material.nif_shader.shadow_map = False
	material.nif_shader.z_buffer_test = True
	material.nif_shader.z_buffer_write = True
	return material


def split_materials(render):
	before = set(bpy.context.scene.objects)
	select_only([render], render)
	bpy.ops.object.mode_set(mode="EDIT")
	bpy.ops.mesh.separate(type="MATERIAL")
	bpy.ops.object.mode_set(mode="OBJECT")
	objects = [render] + [obj for obj in set(bpy.context.scene.objects) - before if obj.type == "MESH"]
	if len(objects) != 2:
		raise RuntimeError(f"expected two material shapes, found {len(objects)}")
	result = []
	for obj in objects:
		select_only([obj], obj)
		bpy.ops.object.material_slot_remove_unused()
		if len(obj.data.materials) != 1:
			raise RuntimeError(f"{obj.name} retained {len(obj.data.materials)} materials")
		material = obj.data.materials[0]
		obj.name = "StuntRampPlanks" if material.name == "stunt_ramp_planks" else "StuntRampFrame"
		obj.data.name = f"{obj.name}Mesh"
		obj.nif_object.flags = 0x8000E
		result.append(obj)
	return result


def create_collision(bounds_min, bounds_max, root):
	launch_y = bounds_min.y + 180.0
	x0 = bounds_min.x + 5.0
	x1 = bounds_max.x - 5.0
	profile = (
		(bounds_max.y, -8.0),
		(bounds_max.y, 0.0),
		(launch_y, bounds_max.z),
		(launch_y, -8.0),
	)
	vertices = [(x, y, z) for x in (x0, x1) for y, z in profile]
	faces = [
		(0, 3, 2, 1),
		(4, 5, 6, 7),
		(0, 1, 5, 4),
		(1, 2, 6, 5),
		(2, 3, 7, 6),
		(3, 0, 4, 7),
	]
	mesh = bpy.data.meshes.new("StuntRampCollisionMesh")
	mesh.from_pydata(vertices, [], faces)
	mesh.update()
	collision = bpy.data.objects.new("StuntRampCollision", mesh)
	bpy.context.scene.collection.objects.link(collision)
	collision.parent = root
	collision.display_type = "WIRE"
	collision.hide_render = True
	havok_material = bpy.data.materials.new("FO_HAV_MAT_WOOD")
	collision.data.materials.append(havok_material)

	select_only([collision], collision)
	bpy.ops.rigidbody.object_add()
	collision.rigid_body.type = "PASSIVE"
	collision.rigid_body.collision_shape = "MESH"
	collision.rigid_body.friction = 0.85
	collision.rigid_body.restitution = 0.03
	collision.nif_collision.body_type = "bhkRigidBody"
	collision.nif_collision.collision_layer = "1"
	collision.nif_collision.motion_system = "MO_SYS_FIXED"
	collision.nif_collision.deactivator_type = "DEACTIVATOR_NEVER"
	collision.nif_collision.solver_deactivation = "SOLVER_DEACTIVATION_OFF"
	collision.nif_collision.quality_type = "MO_QUAL_FIXED"
	collision.nif_collision.mass = 0.0
	collision.nif_collision.penetration_depth = 0.15
	collision.nif_collision.use_blender_properties = False
	return collision, launch_y


def patch_texture_paths(filepath):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses

	replacements = {
		"stunt_ramp_planks.dds": "textures\\drivables\\stunt_ramp_planks.dds",
		"stunt_ramp_frame.dds": "textures\\drivables\\stunt_ramp_frame.dds",
		"stunt_ramp_n.dds": "textures\\drivables\\stunt_ramp_n.dds",
	}
	with open(filepath, "rb") as stream:
		data = NifFormat.NifFile.from_stream(stream)
	for block in [item for root in data.roots for item in root.tree(unique=True)]:
		if not isinstance(block, NifClasses.BSShaderTextureSet):
			continue
		for index, texture in enumerate(block.textures):
			name = os.path.basename(str(texture).replace("\\", "/")).lower()
			if name in replacements:
				block.textures[index] = replacements[name]
	data.validate()
	with open(filepath, "wb") as stream:
		data.write(stream)


def main():
	args = parse_args()
	for path in (args.blend, args.output, args.report):
		os.makedirs(os.path.dirname(path), exist_ok=True)
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0

	result = bpy.ops.wm.fbx_import(filepath=args.input)
	if "FINISHED" not in result:
		raise RuntimeError(f"FBX import failed: {result}")
	meshes = [obj for obj in scene.objects if obj.type == "MESH"]
	if len(meshes) != 1:
		raise RuntimeError(f"expected one FBX mesh, found {len(meshes)}")
	render = meshes[0]
	render.data.transform(render.matrix_world)
	render.parent = None
	render.matrix_world = Matrix.Identity(4)
	render.data.transform(Matrix.Scale(100.0, 4))

	minimum, maximum = world_bounds([render])
	offset = Vector((-(minimum.x + maximum.x) * 0.5, -maximum.y, -minimum.z))
	render.data.transform(Matrix.Translation(offset))
	render.data.update()
	select_only([render], render)
	modifier = render.modifiers.new("Triangulate", "TRIANGULATE")
	modifier.keep_custom_normals = True
	bpy.ops.object.modifier_apply(modifier=modifier.name)

	if len(render.data.materials) != 2:
		raise RuntimeError(f"expected two FBX materials, found {len(render.data.materials)}")
	assignments = [polygon.material_index for polygon in render.data.polygons]
	if set(assignments) != {0, 1}:
		raise RuntimeError(f"unexpected FBX material assignments: {sorted(set(assignments))}")
	normal_path = os.path.join(args.textures, "stunt_ramp_n.dds")
	materials = (
		make_material("stunt_ramp_planks", os.path.join(args.textures, "stunt_ramp_planks.dds"), normal_path),
		make_material("stunt_ramp_frame", os.path.join(args.textures, "stunt_ramp_frame.dds"), normal_path),
	)
	render.data.materials.clear()
	for material in materials:
		render.data.materials.append(material)
	for polygon, assignment in zip(render.data.polygons, assignments):
		polygon.material_index = assignment
	renders = split_materials(render)

	root = bpy.data.objects.new("DrvStuntRamp", None)
	scene.collection.objects.link(root)
	for obj in renders:
		obj.parent = root
	minimum, maximum = world_bounds(renders)
	collision, launch_y = create_collision(minimum, maximum, root)

	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	result = bpy.ops.export_scene.nif(
		filepath=args.output,
		animation="GEOM_NIF",
		force_dds=True,
		optimise_materials=True,
		stripify=False,
		epsilon=0.0,
		scale_correction=1.0,
		use_visible=True,
		use_renderable=False,
		plugin_log_level="INFO",
	)
	if "FINISHED" not in result:
		raise RuntimeError(f"NIF export failed: {result}")
	patch_texture_paths(args.output)

	report = {
		"visual_bounds": [[float(value) for value in minimum], [float(value) for value in maximum]],
		"visual_triangles": sum(count_triangles(obj) for obj in renders),
		"collision_triangles": count_triangles(collision),
		"launch_y": launch_y,
		"approach_y": maximum.y,
		"launch_height": maximum.z,
	}
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))
	print("written ->", args.output)


if __name__ == "__main__":
	main()
