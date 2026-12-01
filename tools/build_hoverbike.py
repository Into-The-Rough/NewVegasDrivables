import argparse
import json
import math
import os
import sys

import bpy
from bpy_extras.io_utils import axis_conversion
from mathutils import Matrix, Vector


SOURCE_OBJECTS = 42
SOURCE_VERTICES = 64090
SOURCE_TRIANGLES = 57552
TARGET_TRIANGLES = 24000
SEAT = Vector((-4.0, 0.0, 58.0))


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--diffuse", required=True)
	parser.add_argument("--normal", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--preview", required=True)
	parser.add_argument("--controls-preview", required=True)
	parser.add_argument("--report", required=True)
	return parser.parse_args(values)


def select_only(objects, active=None):
	bpy.ops.object.select_all(action="DESELECT")
	for obj in objects:
		obj.hide_set(False)
		obj.select_set(True)
	bpy.context.view_layer.objects.active = active or objects[0]


def flatten(obj):
	obj.data.transform(obj.matrix_world)
	obj.matrix_world = Matrix.Identity(4)
	obj.data.update()


def world_bounds(objects):
	points = [obj.matrix_world @ vertex.co for obj in objects for vertex in obj.data.vertices]
	minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
	maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
	return minimum, maximum


def configure_material(diffuse_path, normal_path):
	material = bpy.data.materials.new("hoverbike")
	material.use_nodes = True
	material.use_backface_culling = True
	nodes = material.node_tree.nodes
	nodes.clear()
	output = nodes.new("ShaderNodeOutputMaterial")
	shader = nodes.new("ShaderNodeBsdfPrincipled")
	diffuse = nodes.new("ShaderNodeTexImage")
	normal = nodes.new("ShaderNodeTexImage")
	normal_map = nodes.new("ShaderNodeNormalMap")
	diffuse.name = "Diffuse"
	diffuse.image = bpy.data.images.load(diffuse_path, check_existing=False)
	normal.name = "Normal"
	normal.image = bpy.data.images.load(normal_path, check_existing=False)
	normal.image.colorspace_settings.name = "Non-Color"
	shader.inputs["Roughness"].default_value = 0.56
	shader.inputs["Specular IOR Level"].default_value = 0.38
	links = material.node_tree.links
	links.new(diffuse.outputs["Color"], shader.inputs["Base Color"])
	links.new(normal.outputs["Color"], normal_map.inputs["Color"])
	links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])
	links.new(normal.outputs["Color"], shader.inputs[5])
	links.new(shader.outputs["BSDF"], output.inputs["Surface"])
	material.nif_shader.bs_shadertype = "BSShaderPPLightingProperty"
	material.nif_shader.specular = True
	material.nif_shader.remappable_textures = True
	material.nif_shader.z_buffer_test = True
	material.nif_shader.z_buffer_write = True
	return material


def prepare_mesh(input_path, material):
	bpy.ops.wm.obj_import(filepath=input_path, forward_axis="NEGATIVE_Y", up_axis="Z")
	meshes = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
	if len(meshes) != SOURCE_OBJECTS:
		raise RuntimeError(f"source has {len(meshes)} mesh objects, expected {SOURCE_OBJECTS}")
	for obj in meshes:
		flatten(obj)
	vertices = sum(len(obj.data.vertices) for obj in meshes)
	triangles = 0
	for obj in meshes:
		obj.data.calc_loop_triangles()
		triangles += len(obj.data.loop_triangles)
	if vertices != SOURCE_VERTICES or triangles != SOURCE_TRIANGLES:
		raise RuntimeError(f"source changed: {vertices} vertices, {triangles} triangles")
	select_only(meshes, meshes[0])
	bpy.ops.object.join()
	body = bpy.context.view_layer.objects.active
	body.name = "HoverBikeBody"
	body.data.name = "HoverBikeBody_Mesh"
	modifier = body.modifiers.new("GameMesh", "DECIMATE")
	modifier.decimate_type = "COLLAPSE"
	modifier.ratio = TARGET_TRIANGLES / triangles
	modifier.use_collapse_triangulate = True
	select_only([body], body)
	bpy.ops.object.modifier_apply(modifier=modifier.name)
	triangulate = body.modifiers.new("Triangulate", "TRIANGULATE")
	bpy.ops.object.modifier_apply(modifier=triangulate.name)
	for polygon in body.data.polygons:
		polygon.use_smooth = True
	body.data.calc_loop_triangles()
	body.data.materials.clear()
	body.data.materials.append(material)
	body.nif_object.flags = 0x8000E
	return body, vertices, triangles, len(body.data.loop_triangles)


def create_box(name, dimensions, location):
	half = Vector(dimensions) * 0.5
	vertices = [(x, y, z) for x in (-half.x, half.x) for y in (-half.y, half.y)
		for z in (-half.z, half.z)]
	faces = [
		(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1),
		(2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3),
	]
	mesh = bpy.data.meshes.new(f"{name}_Mesh")
	mesh.from_pydata(vertices, [], faces)
	mesh.update()
	obj = bpy.data.objects.new(name, mesh)
	bpy.context.scene.collection.objects.link(obj)
	obj.location = location
	return obj


def create_segment(name, start, end, thickness):
	start, end = Vector(start), Vector(end)
	direction = end - start
	bpy.ops.mesh.primitive_cylinder_add(vertices=8, radius=thickness * 0.5,
		depth=direction.length, location=(0, 0, 0))
	obj = bpy.context.object
	obj.name = name
	rotation = Vector((0, 0, 1)).rotation_difference(direction.normalized()).to_matrix().to_4x4()
	obj.matrix_world = Matrix.Translation((start + end) * 0.5) @ rotation
	return obj


def create_rider_preview():
	pelvis = SEAT + Vector((0, 0, 3))
	parts = [
		create_segment("RiderTorso", pelvis, (-3, 0, 92), 17),
		create_segment("RiderNeck", (-3, 0, 92), (0, 0, 101), 8),
		create_segment("RiderLeftThigh", pelvis + Vector((0, 6, 0)), (15, 19, 39), 8),
		create_segment("RiderLeftCalf", (15, 19, 39), (42, 19, 18), 7),
		create_segment("RiderRightThigh", pelvis + Vector((0, -6, 0)), (15, -19, 39), 8),
		create_segment("RiderRightCalf", (15, -19, 39), (42, -19, 18), 7),
		create_segment("RiderLeftUpperArm", (-2, 8, 87), (24, 24, 88), 6),
		create_segment("RiderLeftForearm", (24, 24, 88), (57, 32, 88), 5),
		create_segment("RiderRightUpperArm", (-2, -8, 87), (24, -24, 88), 6),
		create_segment("RiderRightForearm", (24, -24, 88), (57, -32, 88), 5),
	]
	bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=7, location=(2, 0, 109))
	parts.append(bpy.context.object)
	select_only(parts, parts[0])
	bpy.ops.object.join()
	rider = bpy.context.view_layer.objects.active
	rider.name = "HoverBikeRiderPreview"
	material = bpy.data.materials.new("HoverBikeRiderPreviewMaterial")
	material.diffuse_color = (0.12, 0.18, 0.24, 1)
	rider.data.materials.append(material)
	return rider


def look_at(obj, target):
	obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()


def configure_preview(output):
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 1200
	scene.render.resolution_y = 900
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.render.filepath = output
	scene.world = bpy.data.worlds.new("HoverBikeWorld")
	scene.world.use_nodes = True
	scene.world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.035, 0.035, 0.035, 1)
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.8
	bpy.ops.mesh.primitive_plane_add(size=300, location=(0, 0, -0.1))
	ground = bpy.context.object
	ground.name = "PreviewGround"
	ground_material = bpy.data.materials.new("PreviewGroundMaterial")
	ground_material.diffuse_color = (0.07, 0.07, 0.07, 1)
	ground.data.materials.append(ground_material)
	for name, energy, size, location in (
		("Key", 120000, 45, (120, -120, 175)),
		("Fill", 70000, 55, (-100, 100, 130)),
	):
		light_data = bpy.data.lights.new(name, "AREA")
		light_data.energy = energy
		light_data.shape = "DISK"
		light_data.size = size
		light = bpy.data.objects.new(name, light_data)
		scene.collection.objects.link(light)
		light.location = location
		look_at(light, (0, 0, 55))
	camera_data = bpy.data.cameras.new("HoverBikeCamera")
	camera = bpy.data.objects.new("HoverBikeCamera", camera_data)
	scene.collection.objects.link(camera)
	scene.camera = camera
	camera.location = (185, -235, 135)
	camera.data.type = "ORTHO"
	camera.data.ortho_scale = 240
	look_at(camera, (0, 0, 55))
	scene.view_settings.look = "AgX - Medium High Contrast"
	scene.view_settings.exposure = 1
	bpy.ops.render.render(write_still=True)
	return ground


def create_armature():
	armature_data = bpy.data.armatures.new("hoverbike_skeleton")
	armature = bpy.data.objects.new("skeleton", armature_data)
	bpy.context.scene.collection.objects.link(armature)
	armature.show_in_front = True
	armature.nif_object.nodetype = "BSFadeNode"
	armature.nif_object.flags = 0x8000E
	armature.nif_object.bsxflags = 16
	armature_data.nif_armature.axis_forward = "X"
	armature_data.nif_armature.axis_up = "Y"
	armature_data.nif_armature.skeleton_id = 0
	correction_inv = axis_conversion(from_forward="X", from_up="Y").to_4x4().inverted()
	identity = Matrix.Identity(4)
	bones = [
		("Bip01", None, Matrix.Rotation(math.radians(-90), 4, "Z")),
		("Base", "Bip01", identity),
		("RotControl", "Base", identity),
		("Body", "RotControl", identity),
		("HoverSeat", "RotControl", Matrix.Translation(SEAT)),
		("HoverContactFL", "RotControl", Matrix.Translation((62, 30, 18))),
		("HoverContactFR", "RotControl", Matrix.Translation((62, -30, 18))),
		("HoverContactRL", "RotControl", Matrix.Translation((-62, 30, 18))),
		("HoverContactRR", "RotControl", Matrix.Translation((-62, -30, 18))),
		("HoverThrusterFront", "RotControl", Matrix.Translation((72, 0, 29))),
		("HoverThrusterRear", "RotControl", Matrix.Translation((-72, 0, 29))),
	]
	select_only([armature], armature)
	bpy.ops.object.mode_set(mode="EDIT")
	created = {}
	for name, parent_name, nif_matrix in bones:
		bone = armature_data.edit_bones.new(name)
		bone.tail = Vector((0, 0, 4))
		bone.matrix = nif_matrix @ correction_inv
		bone.length = 4
		if parent_name:
			bone.parent = created[parent_name]
			bone.use_connect = False
		created[name] = bone
	bpy.ops.object.mode_set(mode="OBJECT")
	return armature


def skin_mesh(obj, armature):
	obj.parent = armature
	obj.matrix_parent_inverse = Matrix.Identity(4)
	obj.matrix_basis = Matrix.Identity(4)
	obj.nif_object.skeleton_root = armature.name
	obj.vertex_groups.clear()
	group = obj.vertex_groups.new(name="Body")
	group.add(range(len(obj.data.vertices)), 1.0, "REPLACE")
	body_part = obj.data.attributes.get("BP_TORSO")
	if body_part is None:
		body_part = obj.data.attributes.new("BP_TORSO", "BOOLEAN", "FACE")
	for polygon in body_part.data:
		polygon.value = True
	modifier = obj.modifiers.new("Armature", "ARMATURE")
	modifier.object = armature
	modifier.use_vertex_groups = True
	modifier.use_bone_envelopes = False


def add_bound(armature, minimum, maximum):
	visual = maximum - minimum
	dimensions = Vector((visual.y, visual.x, visual.z))
	centre_mesh = (minimum + maximum) * 0.5
	centre = Vector((centre_mesh.y, centre_mesh.x, centre_mesh.z))
	bound = create_box("HoverBikeBound", dimensions, centre)
	select_only([bound], bound)
	bpy.ops.rigidbody.object_add()
	bound.rigid_body.type = "ACTIVE"
	bound.rigid_body.collision_shape = "BOX"
	bound.rigid_body.kinematic = True
	bound.rigid_body.mass = 25
	bound.hide_render = True
	bound.parent = armature
	bound.matrix_parent_inverse = Matrix.Identity(4)
	bound.matrix_basis = Matrix.Translation(centre)
	return bound, dimensions, centre


def export_nif(filepath, objects):
	os.makedirs(os.path.dirname(filepath), exist_ok=True)
	select_only(objects, objects[0])
	result = bpy.ops.export_scene.nif(
		filepath=filepath,
		animation="GEOM_NIF",
		stripify=False,
		scale_correction=1.0,
		force_dds=True,
		use_selected=True,
		use_visible=False,
		use_renderable=False,
		use_active_collection=False,
		skin_partition=True,
		max_bones_per_partition=18,
		max_bones_per_vertex=4,
		pad_bones=False,
		plugin_log_level="INFO",
		pyffi_log_level="WARNING",
	)
	if "FINISHED" not in result:
		raise RuntimeError(f"NIF export failed for {filepath}: {result}")


def patch_body(filepath):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses
	with open(filepath, "rb") as stream:
		data = NifFormat.NifFile.from_stream(stream)
	blocks = [block for root in data.roots for block in root.tree(unique=True)]
	affected_bones = []
	skeleton_roots = set()
	for block in blocks:
		if isinstance(block, NifClasses.NiGeometry) and block.is_skin():
			affected_bones.extend(block.flatten_skin())
			skeleton_roots.add(block.skin_instance.skeleton_root)
	affected_bones = set(affected_bones)
	for skeleton_root in skeleton_roots:
		children = [child for child in skeleton_root.children
			if not isinstance(child, NifClasses.NiNode) or child in affected_bones]
		skeleton_root.num_children = len(children)
		skeleton_root.reset_field("children")
		for index, child in enumerate(children):
			skeleton_root.children[index] = child
	for block in blocks:
		if not isinstance(block, NifClasses.BSShaderTextureSet):
			continue
		for index, texture in enumerate(block.textures):
			path = str(texture).lower()
			if path.endswith("hoverbike_d.dds"):
				block.textures[index] = "textures\\drivables\\hoverbike_d.dds"
			elif path.endswith("hoverbike_n.dds"):
				block.textures[index] = "textures\\drivables\\hoverbike_n.dds"
	data.validate()
	with open(filepath, "wb") as stream:
		data.write(stream)


def align_actor_skeleton(filepath):
	import nifgen.formats.nif as NifFormat
	with open(filepath, "rb") as stream:
		data = NifFormat.NifFile.from_stream(stream)
	bip01 = next((block for root in data.roots for block in root.tree(unique=True)
		if str(getattr(block, "name", "")) == "Bip01"), None)
	if bip01 is None:
		raise RuntimeError("Bip01 is missing from the hover bike skeleton")
	rotation = bip01.rotation
	rotation.m_11 = rotation.m_22 = rotation.m_33 = 1
	rotation.m_12 = rotation.m_13 = rotation.m_21 = 0
	rotation.m_23 = rotation.m_31 = rotation.m_32 = 0
	data.validate()
	with open(filepath, "wb") as stream:
		data.write(stream)


def main():
	args = parse_args()
	for path in (args.blend, args.skeleton, args.body, args.preview,
		args.controls_preview, args.report):
		os.makedirs(os.path.dirname(path), exist_ok=True)
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0
	material = configure_material(args.diffuse, args.normal)
	body, source_vertices, source_triangles, output_triangles = prepare_mesh(args.input, material)
	minimum, maximum = world_bounds([body])
	if maximum.x - minimum.x < 190 or maximum.x - minimum.x > 205:
		raise RuntimeError(f"converted length is {maximum.x - minimum.x}")
	ground = configure_preview(args.preview)
	rider = create_rider_preview()
	scene.render.filepath = args.controls_preview
	bpy.ops.render.render(write_still=True)
	rider.hide_render = True
	ground.hide_render = True
	armature = create_armature()
	skin_mesh(body, armature)
	bound, bound_dimensions, bound_centre = add_bound(armature, minimum, maximum)
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	old_name = armature.name
	old_node_type = armature.nif_object.nodetype
	old_bsx_flags = armature.nif_object.bsxflags
	armature.name = "hoverbike"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	body.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, body])
	patch_body(args.body)
	align_actor_skeleton(args.skeleton)
	armature.name = old_name
	armature.nif_object.nodetype = old_node_type
	armature.nif_object.bsxflags = old_bsx_flags
	report = {
		"source": args.input,
		"source_objects": SOURCE_OBJECTS,
		"source_vertices": source_vertices,
		"source_triangles": source_triangles,
		"output_vertices": len(body.data.vertices),
		"output_triangles": output_triangles,
		"bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"dimensions": list(maximum - minimum),
		"seat": list(SEAT),
		"bound": {"dimensions": list(bound_dimensions), "centre": list(bound_centre)},
		"bones": [bone.name for bone in armature.data.bones],
		"skeleton": args.skeleton,
		"body": args.body,
	}
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
