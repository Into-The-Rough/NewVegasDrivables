import argparse
import json
import os
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

from bl_ext.user_default.io_scene_niftools.modules.nif_import.property.node_wrapper import create_shader_group


SCALE = 140.0
VISUAL_TRIANGLES = 5000
COLLISION_TRIANGLES = 300
SOURCE_TRIANGLES = 1981946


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
	return parser.parse_args(values)


def select_only(objects, active=None):
	bpy.ops.object.select_all(action="DESELECT")
	for obj in objects:
		obj.hide_set(False)
		obj.select_set(True)
	bpy.context.view_layer.objects.active = active or objects[0]


def world_bounds(objects):
	points = [obj.matrix_world @ vertex.co for obj in objects
		for vertex in obj.data.vertices]
	return (
		Vector(tuple(min(point[axis] for point in points) for axis in range(3))),
		Vector(tuple(max(point[axis] for point in points) for axis in range(3))),
	)


def count_triangles(obj):
	obj.data.calc_loop_triangles()
	return len(obj.data.loop_triangles)


def decimate(obj, target):
	before = count_triangles(obj)
	select_only([obj], obj)
	modifier = obj.modifiers.new("FNV optimization", "DECIMATE")
	modifier.decimate_type = "COLLAPSE"
	modifier.ratio = min(1.0, target / before)
	modifier.use_collapse_triangulate = True
	bpy.ops.object.modifier_apply(modifier=modifier.name)
	for polygon in obj.data.polygons:
		polygon.use_smooth = True
	return before, count_triangles(obj)


def make_material(diffuse_path, normal_path):
	material = bpy.data.materials.new("hitching_post")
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


def make_collision(source, root):
	collision = source.copy()
	collision.data = source.data.copy()
	bpy.context.scene.collection.objects.link(collision)
	collision.name = "HitchingPostCollision"
	collision.data.name = "HitchingPostCollisionMesh"
	collision.data.materials.clear()
	collision.data.materials.append(bpy.data.materials.new("FO_HAV_MAT_WOOD"))
	_, triangles = decimate(collision, COLLISION_TRIANGLES)
	collision.parent = root
	collision.display_type = "WIRE"
	collision.hide_render = True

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
	return collision, triangles


def look_at(obj, target):
	obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()


def render_preview(output, bounds_min, bounds_max):
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 1000
	scene.render.resolution_y = 700
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.render.filepath = output
	scene.world = bpy.data.worlds.new("HitchingPostWorld")
	scene.world.use_nodes = True
	scene.world.node_tree.nodes["Background"].inputs["Color"].default_value = (
		0.025, 0.023, 0.02, 1)
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.8

	bpy.ops.mesh.primitive_plane_add(size=900, location=(0, 0, -0.2))
	ground = bpy.context.object
	ground_material = bpy.data.materials.new("HitchingPostGround")
	ground_material.diffuse_color = (0.055, 0.045, 0.032, 1)
	ground.data.materials.append(ground_material)

	target = ((bounds_min + bounds_max) * 0.5)
	for name, energy, size, location in (
		("Key", 120000, 7.0, (260, -330, 300)),
		("Fill", 70000, 8.0, (-240, -100, 190)),
		("Rim", 85000, 6.0, (160, 220, 240)),
	):
		light_data = bpy.data.lights.new(name, "AREA")
		light_data.energy = energy
		light_data.shape = "DISK"
		light_data.size = size
		light = bpy.data.objects.new(name, light_data)
		scene.collection.objects.link(light)
		light.location = location
		look_at(light, target)
	sun_data = bpy.data.lights.new("Sun", "SUN")
	sun_data.energy = 3.0
	sun_data.angle = 0.35
	sun = bpy.data.objects.new("Sun", sun_data)
	scene.collection.objects.link(sun)
	sun.rotation_euler = (0.65, -0.35, -0.75)

	camera_data = bpy.data.cameras.new("HitchingPostCamera")
	camera = bpy.data.objects.new("HitchingPostCamera", camera_data)
	scene.collection.objects.link(camera)
	scene.camera = camera
	camera.location = (300, -390, 230)
	camera.data.type = "ORTHO"
	camera.data.ortho_scale = 340
	look_at(camera, target)
	scene.view_settings.look = "AgX - Medium High Contrast"
	bpy.ops.render.render(write_still=True)


def patch_texture_paths(filepath):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses

	replacements = {
		"hitching_post_d.dds": "textures\\drivables\\hap_horse\\hitching_post_d.dds",
		"hitching_post_n.dds": "textures\\drivables\\hap_horse\\hitching_post_n.dds",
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
	for path in (args.blend, args.output, args.preview, args.report):
		os.makedirs(os.path.dirname(path), exist_ok=True)
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0

	result = bpy.ops.import_scene.fbx(filepath=args.input)
	if "FINISHED" not in result:
		raise RuntimeError(f"FBX import failed: {result}")
	meshes = sorted(
		(obj for obj in scene.objects if obj.type == "MESH"),
		key=count_triangles,
		reverse=True,
	)
	if len(meshes) != 1 or count_triangles(meshes[0]) != SOURCE_TRIANGLES:
		raise RuntimeError("hitching-post FBX mesh contract changed")
	render = meshes[0]
	render.data.transform(render.matrix_world)
	render.parent = None
	render.matrix_world = Matrix.Identity(4)
	render.data.transform(Matrix.Scale(SCALE, 4))
	minimum, maximum = world_bounds([render])
	render.data.transform(Matrix.Translation(Vector((
		-(minimum.x + maximum.x) * 0.5,
		-(minimum.y + maximum.y) * 0.5,
		-minimum.z,
	))))
	render.data.update()

	root = bpy.data.objects.new("DrvHitchingPost", None)
	scene.collection.objects.link(root)
	root.nif_object.nodetype = "BSFadeNode"
	collision, collision_triangles = make_collision(render, root)
	source_triangles, visual_triangles = decimate(render, VISUAL_TRIANGLES)
	render.name = "HitchingPost"
	render.data.name = "HitchingPostMesh"
	render.data.materials.clear()
	render.data.materials.append(make_material(args.diffuse, args.normal))
	render.nif_object.flags = 0x8000E
	render.parent = root
	minimum, maximum = world_bounds([render])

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
	render_preview(args.preview, minimum, maximum)

	report = {
		"schema": "drivables-hitching-post-v1",
		"source_triangles": source_triangles,
		"visual_triangles": visual_triangles,
		"collision_triangles": collision_triangles,
		"scale": SCALE,
		"visual_bounds": [
			[float(value) for value in minimum],
			[float(value) for value in maximum],
		],
	}
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))
	print("written ->", args.output)


if __name__ == "__main__":
	main()
