import argparse
import json
import math
import os
import sys

import bpy
from bpy_extras.io_utils import axis_conversion
from mathutils import Matrix, Vector


SCALE = 40.0
WHEEL_COMPONENT_VERTICES = 170
MESH_BONES = {
	"SkateboardBody": "Body",
	"WheelFL_Geometry": "WheelFL",
	"WheelRL_Geometry": "WheelRL",
}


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


def flatten_mesh(obj):
	mesh = obj.data.copy()
	mesh.transform(obj.matrix_world)
	mesh.update()
	obj.data = mesh
	obj.parent = None
	obj.matrix_world = Matrix.Identity(4)


def component_data(obj):
	mesh = obj.data
	parent = list(range(len(mesh.vertices)))

	def find(index):
		while parent[index] != index:
			parent[index] = parent[parent[index]]
			index = parent[index]
		return index

	def union(left, right):
		left, right = find(left), find(right)
		if left != right:
			parent[right] = left

	for edge in mesh.edges:
		union(*edge.vertices)
	groups = {}
	for vertex in mesh.vertices:
		groups.setdefault(find(vertex.index), []).append(vertex.index)
	components = []
	for indices in groups.values():
		points = [mesh.vertices[index].co for index in indices]
		minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
		maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
		components.append({
			"vertices": indices,
			"minimum": minimum,
			"maximum": maximum,
			"centre": (minimum + maximum) * 0.5,
			"dimensions": maximum - minimum,
		})
	return components


def separate_selected(obj, selected_vertices):
	select_only([obj], obj)
	for vertex in obj.data.vertices:
		vertex.select = vertex.index in selected_vertices
	bpy.ops.object.mode_set(mode="EDIT")
	bpy.ops.mesh.separate(type="SELECTED")
	bpy.ops.object.mode_set(mode="OBJECT")
	selected = [candidate for candidate in bpy.context.selected_objects if candidate.type == "MESH"]
	if len(selected) != 2:
		raise RuntimeError(f"separation made {len(selected)} mesh objects, expected two")
	return next(candidate for candidate in selected if candidate != obj)


def configure_material(diffuse_path, normal_path):
	material = bpy.data.materials.new("skateboard")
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
	shader.inputs["Roughness"].default_value = 0.62
	shader.inputs["Specular IOR Level"].default_value = 0.28

	links = material.node_tree.links
	links.new(diffuse.outputs["Color"], shader.inputs["Base Color"])
	links.new(normal.outputs["Color"], normal_map.inputs["Color"])
	links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])
	links.new(shader.outputs["BSDF"], output.inputs["Surface"])
	links.new(normal.outputs["Color"], shader.inputs[5])

	material.nif_shader.bs_shadertype = "BSShaderPPLightingProperty"
	material.nif_shader.specular = True
	material.nif_shader.remappable_textures = True
	material.nif_shader.z_buffer_test = True
	material.nif_shader.z_buffer_write = True
	return material


def prepare_meshes(input_path, material):
	bpy.ops.wm.fbx_import(filepath=input_path)
	sources = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
	if len(sources) != 3:
		raise RuntimeError(f"source has {len(sources)} meshes, expected three")
	for obj in sources:
		flatten_mesh(obj)
	select_only(sources, sources[0])
	bpy.ops.object.join()
	body = bpy.context.view_layer.objects.active
	minimum_z = min(vertex.co.z for vertex in body.data.vertices)
	for vertex in body.data.vertices:
		vertex.co = Vector((vertex.co.x * SCALE, vertex.co.y * SCALE,
			(vertex.co.z - minimum_z) * SCALE))
	body.data.update()

	components = component_data(body)
	wheels = [component for component in components
		if len(component["vertices"]) == WHEEL_COMPONENT_VERTICES]
	if len(wheels) != 4:
		raise RuntimeError(f"found {len(wheels)} wheel components, expected four")
	wheel_vertices = {index for component in wheels for index in component["vertices"]}
	wheel_object = separate_selected(body, wheel_vertices)
	front_components = [component for component in component_data(wheel_object)
		if component["centre"].x > 0]
	if len(front_components) != 2:
		raise RuntimeError(f"found {len(front_components)} front wheels, expected two")
	front_vertices = {index for component in front_components for index in component["vertices"]}
	front = separate_selected(wheel_object, front_vertices)
	rear = wheel_object

	body.name = "SkateboardBody"
	front.name = "WheelFL_Geometry"
	rear.name = "WheelRL_Geometry"
	meshes = {obj.name: obj for obj in (body, front, rear)}
	for obj in meshes.values():
		obj.data.materials.clear()
		obj.data.materials.append(material)
		obj.nif_object.flags = 0x8000E
		for polygon in obj.data.polygons:
			polygon.use_smooth = True
	centres = {
		"WheelFL_Geometry": sum((component["centre"] for component in component_data(front)), Vector()) * 0.5,
		"WheelRL_Geometry": sum((component["centre"] for component in component_data(rear)), Vector()) * 0.5,
	}
	return meshes, centres, len(components), minimum_z


def world_bounds(objects):
	points = [obj.matrix_world @ vertex.co for obj in objects for vertex in obj.data.vertices]
	minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
	maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
	return minimum, maximum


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
	parts = [
		create_segment("RiderTorso", (0, 0, 61), (6, 0, 90), 17),
		create_segment("RiderNeck", (6, 0, 90), (8, 0, 98), 8),
		create_segment("RiderLeftThigh", (0, 6, 61), (0, 6, 29), 8),
		create_segment("RiderLeftCalf", (0, 6, 29), (0, 6, 1), 7),
		create_segment("RiderRightThigh", (0, -6, 61), (0, -6, 29), 8),
		create_segment("RiderRightCalf", (0, -6, 29), (0, -6, 1), 7),
		create_segment("RiderLeftUpperArm", (5, 8, 86), (5, 28, 82), 6),
		create_segment("RiderLeftForearm", (5, 28, 82), (5, 44, 79), 5),
		create_segment("RiderRightUpperArm", (5, -8, 86), (5, -28, 82), 6),
		create_segment("RiderRightForearm", (5, -28, 82), (5, -44, 79), 5),
	]
	bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=7, location=(9, 0, 106))
	parts.append(bpy.context.object)
	select_only(parts, parts[0])
	bpy.ops.object.join()
	rider = bpy.context.view_layer.objects.active
	rider.name = "SkateboardRiderPreview"
	material = bpy.data.materials.new("SkateboardRiderPreviewMaterial")
	material.diffuse_color = (0.09, 0.16, 0.22, 1)
	rider.data.materials.append(material)
	return rider


def look_at(obj, target):
	obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()


def configure_preview(minimum, maximum, output):
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 1200
	scene.render.resolution_y = 900
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.render.filepath = output
	scene.world = bpy.data.worlds.new("SkateboardWorld")
	scene.world.use_nodes = True
	scene.world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.035, 0.035, 0.035, 1)
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.8
	bpy.ops.mesh.primitive_plane_add(size=180, location=(0, 0, -0.1))
	ground = bpy.context.object
	ground.name = "PreviewGround"
	ground_material = bpy.data.materials.new("PreviewGroundMaterial")
	ground_material.diffuse_color = (0.08, 0.08, 0.08, 1)
	ground.data.materials.append(ground_material)

	for name, energy, size, location in (
		("Key", 120000, 30, (45, -60, 100)),
		("Fill", 70000, 35, (-50, 45, 75)),
	):
		light_data = bpy.data.lights.new(name, "AREA")
		light_data.energy = energy
		light_data.shape = "DISK"
		light_data.size = size
		light = bpy.data.objects.new(name, light_data)
		scene.collection.objects.link(light)
		light.location = location
		look_at(light, (0, 0, 45))
	camera_data = bpy.data.cameras.new("SkateboardCamera")
	camera = bpy.data.objects.new("SkateboardCamera", camera_data)
	scene.collection.objects.link(camera)
	scene.camera = camera
	camera.location = (105, -135, 85)
	camera.data.type = "ORTHO"
	camera.data.ortho_scale = 125
	look_at(camera, (0, 0, 45))
	scene.view_settings.look = "AgX - Medium High Contrast"
	scene.view_settings.exposure = 1
	bpy.ops.render.render(write_still=True)
	return ground


def create_armature(centres):
	armature_data = bpy.data.armatures.new("skateboard_skeleton")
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
		("SteerFL", "RotControl", Matrix.Translation(centres["WheelFL_Geometry"])),
		("WheelFL", "SteerFL", Matrix.Translation(centres["WheelFL_Geometry"])),
		("WheelRL", "RotControl", Matrix.Translation(centres["WheelRL_Geometry"])),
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


def skin_mesh(obj, armature, bone_name):
	obj.parent = armature
	obj.matrix_parent_inverse = Matrix.Identity(4)
	obj.matrix_basis = Matrix.Identity(4)
	obj.nif_object.skeleton_root = armature.name
	obj.vertex_groups.clear()
	group = obj.vertex_groups.new(name=bone_name)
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


def add_bound(armature):
	bound = create_box("SkateboardBound", (72, 32, 24), (0, 0, 12))
	select_only([bound], bound)
	bpy.ops.rigidbody.object_add()
	bound.rigid_body.type = "ACTIVE"
	bound.rigid_body.collision_shape = "BOX"
	bound.rigid_body.kinematic = True
	bound.rigid_body.mass = 15
	bound.hide_render = True
	bound.parent = armature
	bound.matrix_parent_inverse = Matrix.Identity(4)
	bound.matrix_basis = Matrix.Translation((0, 0, 12))
	return bound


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


def patch_nif(filepath):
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
			if path.endswith("skateboard_d.dds"):
				block.textures[index] = "textures\\drivables\\skateboard_d.dds"
			elif path.endswith("skateboard_n.dds"):
				block.textures[index] = "textures\\drivables\\skateboard_n.dds"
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
		raise RuntimeError("Bip01 is missing from the skateboard skeleton")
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
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	material = configure_material(args.diffuse, args.normal)
	meshes, centres, component_count, ground_source = prepare_meshes(args.input, material)
	minimum, maximum = world_bounds(list(meshes.values()))
	total_vertices = sum(len(obj.data.vertices) for obj in meshes.values())
	total_triangles = 0
	for obj in meshes.values():
		obj.data.calc_loop_triangles()
		total_triangles += len(obj.data.loop_triangles)
	if total_vertices != 2900 or total_triangles != 5464:
		raise RuntimeError(f"source geometry changed: {total_vertices} vertices, {total_triangles} triangles")

	rider = create_rider_preview()
	ground = configure_preview(minimum, Vector((maximum.x, maximum.y, 105)), args.preview)
	front_centre = centres["WheelFL_Geometry"]
	rear_centre = centres["WheelRL_Geometry"]
	meshes["WheelFL_Geometry"].matrix_world = (
		Matrix.Translation(front_centre)
		@ Matrix.Rotation(math.radians(16), 4, "Z")
		@ Matrix.Rotation(math.radians(35), 4, "Y")
		@ Matrix.Translation(-front_centre)
	)
	meshes["WheelRL_Geometry"].matrix_world = (
		Matrix.Translation(rear_centre)
		@ Matrix.Rotation(math.radians(-42), 4, "Y")
		@ Matrix.Translation(-rear_centre)
	)
	scene.render.filepath = args.controls_preview
	bpy.ops.render.render(write_still=True)
	for obj in meshes.values():
		obj.matrix_world = Matrix.Identity(4)
	rider.hide_render = True
	ground.hide_render = True

	armature = create_armature(centres)
	for name, bone_name in MESH_BONES.items():
		skin_mesh(meshes[name], armature, bone_name)
	bound = add_bound(armature)
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	old_name = armature.name
	old_node_type = armature.nif_object.nodetype
	old_bsx_flags = armature.nif_object.bsxflags
	armature.name = "skateboard"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for obj in meshes.values():
		obj.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *meshes.values()])
	patch_nif(args.body)
	align_actor_skeleton(args.skeleton)
	armature.name = old_name
	armature.nif_object.nodetype = old_node_type
	armature.nif_object.bsxflags = old_bsx_flags

	wheel_components = []
	for name in ("WheelFL_Geometry", "WheelRL_Geometry"):
		for component in component_data(meshes[name]):
			wheel_components.append({
				"axle": "front" if name == "WheelFL_Geometry" else "rear",
				"centre": list(component["centre"]),
				"dimensions": list(component["dimensions"]),
				"vertices": len(component["vertices"]),
			})
	report = {
		"source": args.input,
		"source_ground_z": ground_source,
		"scale": SCALE,
		"vertices": total_vertices,
		"triangles": total_triangles,
		"loose_components": component_count,
		"bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"dimensions": list(maximum - minimum),
		"wheel_centres": {name: list(centre) for name, centre in centres.items()},
		"wheel_components": wheel_components,
		"bones": [bone.name for bone in armature.data.bones],
		"mesh_bones": MESH_BONES,
		"skeleton": args.skeleton,
		"body": args.body,
	}
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
