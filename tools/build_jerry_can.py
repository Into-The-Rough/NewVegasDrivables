import argparse
import json
import os
import sys
from pathlib import Path

import bpy
from mathutils import Vector

from bl_ext.user_default.io_scene_niftools.modules.nif_import.property.node_wrapper import create_shader_group

sys.path.insert(0, str(Path(__file__).resolve().parent))
from dae_mesh import read_dae


SCALE = 17.0


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--diffuse", required=True)
	parser.add_argument("--normal", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--preview", required=True)
	parser.add_argument("--report", required=True)
	parser.add_argument("--root", default="DrvJerryCan")
	return parser.parse_args(values)


def select_only(objects, active=None):
	bpy.ops.object.select_all(action="DESELECT")
	for obj in objects:
		obj.hide_set(False)
		obj.select_set(True)
	bpy.context.view_layer.objects.active = active or objects[0]


def world_bounds(objects):
	points = [obj.matrix_world @ vertex.co for obj in objects for vertex in obj.data.vertices]
	return (
		Vector(tuple(min(point[axis] for point in points) for axis in range(3))),
		Vector(tuple(max(point[axis] for point in points) for axis in range(3))),
	)


def count_triangles(obj):
	obj.data.calc_loop_triangles()
	return len(obj.data.loop_triangles)


def make_material(diffuse_path, normal_path):
	material = bpy.data.materials.new("jerry_can")
	material.use_nodes = True
	material.use_backface_culling = True
	nodes = material.node_tree.nodes
	links = material.node_tree.links
	nodes.clear()

	output = nodes.new("ShaderNodeOutputMaterial")
	shader = nodes.new("ShaderNodeGroup")
	shader.node_tree = create_shader_group("BSShaderPPLightingProperty")
	shader.inputs["Glossiness"].default_value = 28.0
	links.new(shader.outputs["Shader"], output.inputs["Surface"])

	diffuse_image = bpy.data.images.load(diffuse_path, check_existing=False)
	diffuse_image.colorspace_settings.name = "sRGB"
	diffuse = nodes.new("ShaderNodeTexImage")
	diffuse.name = "Diffuse Map"
	diffuse.label = "Diffuse Map"
	diffuse.image = diffuse_image
	links.new(diffuse.outputs["Color"], shader.inputs["Diffuse Map"])

	normal_image = bpy.data.images.load(normal_path, check_existing=False)
	normal_image.colorspace_settings.name = "Non-Color"
	normal = nodes.new("ShaderNodeTexImage")
	normal.name = "Normal Map"
	normal.label = "Normal Map"
	normal.image = normal_image
	links.new(normal.outputs["Color"], shader.inputs["Normal Map"])
	links.new(normal.outputs["Alpha"], shader.inputs["Gloss Map"])

	material.nif_shader.bs_shadertype = "BSShaderPPLightingProperty"
	material.nif_shader.specular = True
	material.nif_shader.multiple_textures = False
	material.nif_shader.remappable_textures = True
	material.nif_shader.shadow_map = False
	material.nif_shader.z_buffer_test = True
	material.nif_shader.z_buffer_write = True
	return material


def make_render(input_path, material):
	positions, faces, corner_normals, corner_uvs = read_dae(input_path)
	vertices = [(x * SCALE, -z * SCALE, (y + 1.0) * SCALE) for x, y, z in positions]
	mesh = bpy.data.meshes.new("JerryCanMesh")
	mesh.from_pydata(vertices, [], faces)
	mesh.update()
	if corner_uvs:
		uv_layer = mesh.uv_layers.new(name="UVMap")
		for loop, uv in zip(uv_layer.data, corner_uvs):
			loop.uv = uv
	if corner_normals:
		normals = [Vector((x, -z, y)).normalized() for x, y, z in corner_normals]
		for polygon in mesh.polygons:
			polygon.use_smooth = True
		mesh.normals_split_custom_set(normals)
	render = bpy.data.objects.new("JerryCan", mesh)
	bpy.context.scene.collection.objects.link(render)
	render.data.materials.append(material)
	render.nif_object.flags = 0x8000E
	return render


def create_collision(bounds_min, bounds_max, root):
	x0, y0, z0 = bounds_min
	x1, y1, z1 = bounds_max
	vertices = [
		(x0, y0, z0), (x0, y0, z1), (x0, y1, z0), (x0, y1, z1),
		(x1, y0, z0), (x1, y0, z1), (x1, y1, z0), (x1, y1, z1),
	]
	faces = [
		(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1),
		(2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3),
	]
	mesh = bpy.data.meshes.new("JerryCanCollisionMesh")
	mesh.from_pydata(vertices, [], faces)
	mesh.update()
	collision = bpy.data.objects.new("JerryCanCollision", mesh)
	bpy.context.scene.collection.objects.link(collision)
	collision.parent = root
	collision.display_type = "WIRE"
	collision.hide_render = True
	collision.data.materials.append(bpy.data.materials.new("FO_HAV_MAT_METAL"))

	select_only([collision], collision)
	bpy.ops.rigidbody.object_add()
	collision.rigid_body.type = "ACTIVE"
	collision.rigid_body.collision_shape = "CONVEX_HULL"
	collision.rigid_body.mass = 4.0
	collision.rigid_body.friction = 0.72
	collision.rigid_body.restitution = 0.04
	collision.rigid_body.linear_damping = 0.08
	collision.rigid_body.angular_damping = 0.12
	collision.nif_collision.body_type = "bhkRigidBody"
	collision.nif_collision.collision_layer = "4"
	collision.nif_collision.motion_system = "MO_SYS_BOX_INERTIA"
	collision.nif_collision.deactivator_type = "DEACTIVATOR_SPATIAL"
	collision.nif_collision.solver_deactivation = "SOLVER_DEACTIVATION_LOW"
	collision.nif_collision.quality_type = "MO_QUAL_DEBRIS"
	collision.nif_collision.mass = 4.0
	collision.nif_collision.penetration_depth = 0.15
	collision.nif_collision.use_blender_properties = True
	collision.select_set(False)
	return collision


def look_at(obj, target):
	obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()


def render_preview(output, target_height):
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 768
	scene.render.resolution_y = 768
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.render.filepath = output
	scene.world = bpy.data.worlds.new("JerryCanWorld")
	scene.world.use_nodes = True
	scene.world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.025, 0.03, 0.025, 1)
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.45

	bpy.ops.mesh.primitive_plane_add(size=130, location=(0, 0, -0.15))
	ground = bpy.context.object
	ground_material = bpy.data.materials.new("JerryCanGroundMaterial")
	ground_material.diffuse_color = (0.055, 0.06, 0.05, 1)
	ground.data.materials.append(ground_material)

	for name, energy, size, location in (
		("Key", 90000, 5.0, (42, -55, 58)),
		("Fill", 50000, 6.0, (-38, -12, 35)),
		("Rim", 70000, 4.0, (20, 35, 46)),
	):
		light_data = bpy.data.lights.new(name, "AREA")
		light_data.energy = energy
		light_data.shape = "DISK"
		light_data.size = size
		light = bpy.data.objects.new(name, light_data)
		scene.collection.objects.link(light)
		light.location = location
		look_at(light, (0, 0, target_height))

	camera_data = bpy.data.cameras.new("JerryCanCamera")
	camera = bpy.data.objects.new("JerryCanCamera", camera_data)
	scene.collection.objects.link(camera)
	scene.camera = camera
	camera.location = (46, -62, 39)
	camera.data.type = "ORTHO"
	camera.data.ortho_scale = 45
	look_at(camera, (0, 0, target_height))
	scene.view_settings.look = "AgX - Medium High Contrast"
	bpy.ops.render.render(write_still=True)


def patch_texture_paths(filepath, names):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses

	replacements = {name.lower(): "textures\\drivables\\clutter\\" + name for name in names}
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
	for path in (args.blend, args.output, args.preview, args.report):
		os.makedirs(os.path.dirname(path), exist_ok=True)
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0

	render = make_render(args.input, make_material(args.diffuse, args.normal))
	root = bpy.data.objects.new(args.root, None)
	scene.collection.objects.link(root)
	root.nif_object.nodetype = "BSFadeNode"
	render.parent = root
	minimum, maximum = world_bounds([render])
	collision = create_collision(minimum, maximum, root)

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
	patch_texture_paths(args.output, (os.path.basename(args.diffuse), os.path.basename(args.normal)))
	render_preview(args.preview, (minimum.z + maximum.z) * 0.5)

	report = {
		"visual_bounds": [[float(value) for value in minimum], [float(value) for value in maximum]],
		"visual_triangles": count_triangles(render),
		"collision_triangles": count_triangles(collision),
		"scale": SCALE,
	}
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))
	print("written ->", args.output)


if __name__ == "__main__":
	main()
