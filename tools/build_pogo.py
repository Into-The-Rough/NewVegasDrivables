import argparse
import json
import math
import os
import sys

import bpy
from bpy_extras.io_utils import axis_conversion
from mathutils import Matrix, Vector


TARGET_HEIGHT = 90.0
SOURCE_OBJECTS = {
	"Handles", "Handle_Base", "Cylinder_Base", "Traction_Pegs", "Slide_Shaft",
	"Grip_Tip", "Grip_005", "Grip_003", "Button_001", "Button_002",
	"Button_003", "Button_004", "Button_005", "Button_006", "Button_007",
	"Button_008", "Button_009", "Button_010", "Button_011", "Button_012",
}
MATERIAL_GROUPS = {
	"blinn1": "PogoPainted",
	"Silver_MAT": "PogoMetal",
	"Rubber_Mat": "PogoRubber",
	"Rubber_Mat1": "PogoRubber",
}
GROUP_TEXTURES = {
	"PogoPainted": ("pogo_d.dds", "pogo_n.dds", 0.62, 0.30),
	"PogoMetal": ("pogo_metal_d.dds", "pogo_metal_n.dds", 0.30, 0.62),
	"PogoRubber": ("pogo_rubber_d.dds", "pogo_rubber_n.dds", 0.88, 0.10),
}


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--textures", required=True)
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


def world_bounds(objects):
	points = [obj.matrix_world @ vertex.co for obj in objects for vertex in obj.data.vertices]
	minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
	maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
	return minimum, maximum


def source_contract(meshes):
	names = {obj.name for obj in meshes}
	if names != SOURCE_OBJECTS:
		raise RuntimeError("source object set changed: " + ", ".join(sorted(names)))
	vertices = sum(len(obj.data.vertices) for obj in meshes)
	triangles = 0
	for obj in meshes:
		obj.data.calc_loop_triangles()
		triangles += len(obj.data.loop_triangles)
		if len(obj.data.materials) != 1 or obj.data.materials[0].name not in MATERIAL_GROUPS:
			raise RuntimeError(f"{obj.name} has an unexpected material")
	if vertices != 5990 or triangles != 11952:
		raise RuntimeError(f"source changed: {vertices} vertices, {triangles} triangles")
	return vertices, triangles


def orient_and_scale(meshes):
	minimum, maximum = world_bounds(meshes)
	centre = (minimum + maximum) * 0.5
	scale = TARGET_HEIGHT / (maximum.z - minimum.z)
	transform = Matrix.Scale(scale, 4) @ Matrix.Rotation(math.radians(90), 4, "Z") \
		@ Matrix.Translation((-centre.x, -centre.y, -minimum.z))
	for obj in meshes:
		obj.data.transform(transform @ obj.matrix_world)
		obj.matrix_world = Matrix.Identity(4)
		obj.data.update()
	return scale


def configure_material(name, diffuse_path, normal_path, roughness, specular):
	material = bpy.data.materials.new(name)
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
	shader.inputs["Roughness"].default_value = roughness
	shader.inputs["Specular IOR Level"].default_value = specular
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


def combine_by_material(meshes, materials):
	groups = {}
	for obj in meshes:
		group = MATERIAL_GROUPS[obj.data.materials[0].name]
		groups.setdefault(group, []).append(obj)
	combined = {}
	for name, objects in groups.items():
		select_only(objects, objects[0])
		if len(objects) > 1:
			bpy.ops.object.join()
		obj = bpy.context.view_layer.objects.active
		obj.name = name
		obj.data.name = f"{name}_Mesh"
		for polygon in obj.data.polygons:
			polygon.material_index = 0
		obj.data.materials.clear()
		obj.data.materials.append(materials[name])
		obj.nif_object.flags = 0x8000E
		combined[name] = obj
	return combined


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


def create_rider_preview(peg_top, grip_z, grip_y):
	pelvis_z = peg_top + 47
	shoulder_z = pelvis_z + 31
	parts = [
		create_segment("RiderTorso", (0, 0, pelvis_z), (0, 0, shoulder_z), 17),
		create_segment("RiderNeck", (0, 0, shoulder_z), (1, 0, shoulder_z + 8), 8),
		create_segment("RiderLeftThigh", (0, 6, pelvis_z), (5, 9, peg_top + 23), 8),
		create_segment("RiderLeftCalf", (5, 9, peg_top + 23), (0, grip_y * 0.67, peg_top + 2), 7),
		create_segment("RiderRightThigh", (0, -6, pelvis_z), (5, -9, peg_top + 23), 8),
		create_segment("RiderRightCalf", (5, -9, peg_top + 23), (0, -grip_y * 0.67, peg_top + 2), 7),
		create_segment("RiderLeftUpperArm", (0, 8, shoulder_z - 5), (5, 11, grip_z + 10), 6),
		create_segment("RiderLeftForearm", (5, 11, grip_z + 10), (0, grip_y * 0.82, grip_z), 5),
		create_segment("RiderRightUpperArm", (0, -8, shoulder_z - 5), (5, -11, grip_z + 10), 6),
		create_segment("RiderRightForearm", (5, -11, grip_z + 10), (0, -grip_y * 0.82, grip_z), 5),
	]
	bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=7,
		location=(2, 0, shoulder_z + 16))
	parts.append(bpy.context.object)
	select_only(parts, parts[0])
	bpy.ops.object.join()
	rider = bpy.context.view_layer.objects.active
	rider.name = "PogoRiderPreview"
	material = bpy.data.materials.new("PogoRiderPreviewMaterial")
	material.diffuse_color = (0.12, 0.18, 0.24, 1)
	rider.data.materials.append(material)
	return rider, pelvis_z


def look_at(obj, target):
	obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()


def configure_preview(output):
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 1200
	scene.render.resolution_y = 1000
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.render.filepath = output
	scene.world = bpy.data.worlds.new("PogoWorld")
	scene.world.use_nodes = True
	scene.world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.035, 0.035, 0.035, 1)
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.8
	bpy.ops.mesh.primitive_plane_add(size=210, location=(0, 0, -0.1))
	ground = bpy.context.object
	ground.name = "PreviewGround"
	ground_material = bpy.data.materials.new("PreviewGroundMaterial")
	ground_material.diffuse_color = (0.07, 0.07, 0.07, 1)
	ground.data.materials.append(ground_material)
	for name, energy, size, location in (
		("Key", 110000, 35, (70, -75, 145)),
		("Fill", 65000, 45, (-55, 65, 105)),
	):
		light_data = bpy.data.lights.new(name, "AREA")
		light_data.energy = energy
		light_data.shape = "DISK"
		light_data.size = size
		light = bpy.data.objects.new(name, light_data)
		scene.collection.objects.link(light)
		light.location = location
		look_at(light, (0, 0, 62))
	camera_data = bpy.data.cameras.new("PogoCamera")
	camera = bpy.data.objects.new("PogoCamera", camera_data)
	scene.collection.objects.link(camera)
	scene.camera = camera
	camera.location = (120, -145, 98)
	camera.data.type = "ORTHO"
	camera.data.ortho_scale = 164
	look_at(camera, (0, 0, 66))
	scene.view_settings.look = "AgX - Medium High Contrast"
	scene.view_settings.exposure = 1
	return ground


def create_armature(seat_z, targets):
	armature_data = bpy.data.armatures.new("pogo_skeleton")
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
		("PogoSeat", "RotControl", Matrix.Translation((0, 0, seat_z))),
		("PogoContact", "RotControl", Matrix.Translation((0, 0, 1))),
		("PogoPelvis", "RotControl", Matrix.Translation(targets["pelvis"])),
		("PogoGripL", "RotControl", Matrix.Translation(targets["grip_l"])),
		("PogoGripR", "RotControl", Matrix.Translation(targets["grip_r"])),
		("PogoFootL", "RotControl", Matrix.Translation(targets["foot_l"])),
		("PogoFootR", "RotControl", Matrix.Translation(targets["foot_r"])),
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
	dimensions = Vector((max(visual.y, 30.0), max(visual.x, 18.0), visual.z + 2.0))
	centre = Vector((0, 0, dimensions.z * 0.5))
	bound = create_box("PogoBound", dimensions, centre)
	select_only([bound], bound)
	bpy.ops.rigidbody.object_add()
	bound.rigid_body.type = "ACTIVE"
	bound.rigid_body.collision_shape = "BOX"
	bound.rigid_body.kinematic = True
	bound.rigid_body.mass = 20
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
	paths = {filename: f"textures\\drivables\\{filename}" for values in GROUP_TEXTURES.values()
		for filename in values[:2]}
	for block in blocks:
		if not isinstance(block, NifClasses.BSShaderTextureSet):
			continue
		for index, texture in enumerate(block.textures):
			path = str(texture).lower()
			for filename, replacement in paths.items():
				if path.endswith(filename):
					block.textures[index] = replacement
					break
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
		raise RuntimeError("Bip01 is missing from the pogo skeleton")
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
	bpy.ops.import_scene.fbx(filepath=args.input)
	meshes = [obj for obj in scene.objects if obj.type == "MESH"]
	source_vertices, source_triangles = source_contract(meshes)
	scale = orient_and_scale(meshes)
	peg_minimum, peg_maximum = world_bounds([next(obj for obj in meshes if obj.name == "Traction_Pegs")])
	grip_objects = [obj for obj in meshes if obj.name in {"Grip_003", "Grip_005"}]
	grip_minimum, grip_maximum = world_bounds(grip_objects)
	grip_centres = []
	for obj in grip_objects:
		obj_minimum, obj_maximum = world_bounds([obj])
		grip_centres.append((obj_minimum + obj_maximum) * 0.5)
	grip_centres.sort(key=lambda point: point.y)
	if len(grip_centres) != 2 or grip_centres[0].y >= 0 or grip_centres[1].y <= 0:
		raise RuntimeError("pogo grips do not form a left/right pair")
	foot_y = max(abs(grip_minimum.y), abs(grip_maximum.y)) * 0.67
	targets = {
		"pelvis": Vector((7.0, 0.0, peg_maximum.z + 47.0)),
		"grip_l": grip_centres[0],
		"grip_r": grip_centres[1],
		"foot_l": Vector((0.0, -foot_y, peg_maximum.z)),
		"foot_r": Vector((0.0, foot_y, peg_maximum.z)),
	}
	materials = {}
	for name, values in GROUP_TEXTURES.items():
		diffuse, normal, roughness, specular = values
		materials[name] = configure_material(name,
			os.path.join(args.textures, diffuse), os.path.join(args.textures, normal),
			roughness, specular)
	combined = combine_by_material(meshes, materials)
	for obj in list(scene.objects):
		if obj not in combined.values():
			bpy.data.objects.remove(obj, do_unlink=True)
	for material in list(bpy.data.materials):
		if material.users == 0:
			bpy.data.materials.remove(material)
	for image in list(bpy.data.images):
		if image.users == 0:
			bpy.data.images.remove(image)
	minimum, maximum = world_bounds(list(combined.values()))
	rider, seat_z = create_rider_preview(peg_maximum.z,
		(grip_minimum.z + grip_maximum.z) * 0.5,
		max(abs(grip_minimum.y), abs(grip_maximum.y)))
	ground = configure_preview(args.preview)
	rider.hide_render = True
	bpy.ops.render.render(write_still=True)
	rider.hide_render = False
	scene.render.filepath = args.controls_preview
	bpy.ops.render.render(write_still=True)
	rider.hide_render = True
	ground.hide_render = True
	armature = create_armature(seat_z, targets)
	for obj in combined.values():
		skin_mesh(obj, armature)
	bound, bound_dimensions, bound_centre = add_bound(armature, minimum, maximum)
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	old_name = armature.name
	old_node_type = armature.nif_object.nodetype
	old_bsx_flags = armature.nif_object.bsxflags
	armature.name = "pogo"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for obj in combined.values():
		obj.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *combined.values()])
	patch_body(args.body)
	align_actor_skeleton(args.skeleton)
	armature.name = old_name
	armature.nif_object.nodetype = old_node_type
	armature.nif_object.bsxflags = old_bsx_flags
	mesh_report = {}
	for name, obj in combined.items():
		obj.data.calc_loop_triangles()
		mesh_report[name] = {
			"vertices": len(obj.data.vertices),
			"triangles": len(obj.data.loop_triangles),
		}
	report = {
		"source": os.path.basename(args.input),
		"source_vertices": source_vertices,
		"source_triangles": source_triangles,
		"source_objects": len(meshes),
		"scale": scale,
		"bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"dimensions": list(maximum - minimum),
		"peg_top": peg_maximum.z,
		"grip_z": (grip_minimum.z + grip_maximum.z) * 0.5,
		"seat": [0, 0, seat_z],
		"rider_targets": {name: list(point) for name, point in targets.items()},
		"meshes": mesh_report,
		"bound": {"dimensions": list(bound_dimensions), "centre": list(bound_centre)},
		"bones": [bone.name for bone in armature.data.bones],
		"skeleton": args.skeleton,
		"body": args.body,
	}
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
