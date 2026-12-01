import argparse
import json
import math
import os
import sys
from pathlib import Path

import bpy
from bpy_extras.io_utils import axis_conversion
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from dae_mesh import read_dae


REAR_WHEEL_RADIUS = 28.0
REAR_SOURCE_CENTRE = Vector((-0.460775, -0.388206, 0.0))
COMPONENT_BONES = {
	"WheelchairBody": "Body",
	"WheelchairCasterForkL": "SteerFL",
	"WheelchairCasterForkR": "SteerFR",
	"WheelchairCasterL": "WheelFL",
	"WheelchairCasterR": "WheelFR",
	"WheelchairWheelL": "WheelRL",
	"WheelchairWheelR": "WheelRR",
}
CASTER_LEFT = {6}
CASTER_RIGHT = {7}
CASTER_FORK_LEFT = {45}
CASTER_FORK_RIGHT = {46}
CASTER_ALIGNMENT_DEGREES = {"L": -60.0, "R": -10.0}
REAR_LEFT = {1, 3, 5, 22, 58, 61, 62, 65, 66, 69}
REAR_RIGHT = {0, 2, 4, 21, 59, 60, 63, 64, 67, 68}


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


def welded_components(positions, faces):
	unique = {}
	vertex_map = []
	for point in positions:
		key = tuple(round(value, 6) for value in point[:3])
		vertex_map.append(unique.setdefault(key, len(unique)))
	coordinates = [None] * len(unique)
	for point, index in unique.items():
		coordinates[index] = Vector(point)
	adjacency = [set() for _ in coordinates]
	vertex_faces = [[] for _ in coordinates]
	used = set()
	for face_index, face in enumerate(faces):
		a, b, c = [vertex_map[index] for index in face]
		used.update((a, b, c))
		adjacency[a].update((b, c))
		adjacency[b].update((a, c))
		adjacency[c].update((a, b))
		for vertex in (a, b, c):
			vertex_faces[vertex].append(face_index)
	components = []
	seen = set()
	for start in sorted(used):
		if start in seen:
			continue
		pending = [start]
		seen.add(start)
		vertices = []
		while pending:
			vertex = pending.pop()
			vertices.append(vertex)
			for neighbour in adjacency[vertex]:
				if neighbour not in seen:
					seen.add(neighbour)
					pending.append(neighbour)
		face_indices = sorted({face for vertex in vertices for face in vertex_faces[vertex]})
		points = [coordinates[vertex] for vertex in vertices]
		minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
		maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
		components.append({
			"faces": face_indices,
			"vertices": len(vertices),
			"minimum": minimum,
			"maximum": maximum,
			"centre": (minimum + maximum) * 0.5,
			"dimensions": maximum - minimum,
		})
	components.sort(key=lambda item: (
		item["vertices"], tuple(item["minimum"]), tuple(item["maximum"])), reverse=True)
	return components


def component_groups(components):
	groups = {name: [] for name in COMPONENT_BONES}
	assigned = CASTER_LEFT | CASTER_RIGHT | CASTER_FORK_LEFT | CASTER_FORK_RIGHT | REAR_LEFT | REAR_RIGHT
	for index, component in enumerate(components):
		if index in CASTER_LEFT:
			name = "WheelchairCasterL"
		elif index in CASTER_RIGHT:
			name = "WheelchairCasterR"
		elif index in CASTER_FORK_LEFT:
			name = "WheelchairCasterForkL"
		elif index in CASTER_FORK_RIGHT:
			name = "WheelchairCasterForkR"
		elif index in REAR_LEFT:
			name = "WheelchairWheelL"
		elif index in REAR_RIGHT:
			name = "WheelchairWheelR"
		else:
			name = "WheelchairBody"
		groups[name].extend(component["faces"])
	if assigned - set(range(len(components))):
		raise RuntimeError("wheelchair component table exceeds the source component count")
	return groups


def configure_material(diffuse_path, normal_path):
	material = bpy.data.materials.new("wheelchair")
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
	shader.inputs["Roughness"].default_value = 0.68
	shader.inputs["Specular IOR Level"].default_value = 0.30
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


def make_mesh(name, positions, faces, corner_normals, corner_uvs, face_indices, transform):
	used = sorted({vertex for face_index in face_indices for vertex in faces[face_index]})
	remap = {old: new for new, old in enumerate(used)}
	mapped_positions = [transform(positions[index], False) for index in used]
	mapped_faces = [tuple(remap[index] for index in faces[face_index]) for face_index in face_indices]
	mesh = bpy.data.meshes.new(f"{name}_Mesh")
	mesh.from_pydata(mapped_positions, [], mapped_faces)
	mesh.update()
	if corner_uvs:
		uv_layer = mesh.uv_layers.new(name="UVMap")
		source_uvs = [corner_uvs[face_index * 3 + corner]
			for face_index in face_indices for corner in range(3)]
		for loop, uv in zip(uv_layer.data, source_uvs):
			loop.uv = uv
	if corner_normals:
		normals = [transform(corner_normals[face_index * 3 + corner], True)
			for face_index in face_indices for corner in range(3)]
		for polygon in mesh.polygons:
			polygon.use_smooth = True
		mesh.normals_split_custom_set(normals)
	obj = bpy.data.objects.new(name, mesh)
	bpy.context.scene.collection.objects.link(obj)
	obj.nif_object.flags = 0x8000E
	return obj


def world_bounds(objects):
	points = [obj.matrix_world @ vertex.co for obj in objects for vertex in obj.data.vertices]
	minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
	maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
	return minimum, maximum


def object_centre(obj):
	minimum, maximum = world_bounds([obj])
	return (minimum + maximum) * 0.5


def caster_pivot(obj):
	top = max(vertex.co.z for vertex in obj.data.vertices)
	points = [vertex.co for vertex in obj.data.vertices if abs(vertex.co.z - top) < 0.001]
	return sum(points, Vector()) / len(points)


def align_caster(meshes, side):
	pivot = caster_pivot(meshes[f"WheelchairCasterFork{side}"])
	angle = math.radians(CASTER_ALIGNMENT_DEGREES[side])
	matrix = Matrix.Translation(pivot) @ Matrix.Rotation(angle, 4, "Z") @ Matrix.Translation(-pivot)
	for name in (f"WheelchairCasterFork{side}", f"WheelchairCaster{side}"):
		meshes[name].data.transform(matrix)
		meshes[name].data.update()
	return pivot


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


def look_at(obj, target):
	obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()


def configure_preview(minimum, maximum, output):
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 1200
	scene.render.resolution_y = 1000
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.render.filepath = output
	scene.world = bpy.data.worlds.new("WheelchairWorld")
	scene.world.use_nodes = True
	scene.world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.035, 0.035, 0.035, 1)
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.8
	bpy.ops.mesh.primitive_plane_add(size=260, location=(0, 0, -0.1))
	ground = bpy.context.object
	ground.name = "PreviewGround"
	ground_material = bpy.data.materials.new("PreviewGroundMaterial")
	ground_material.diffuse_color = (0.07, 0.07, 0.07, 1)
	ground.data.materials.append(ground_material)
	for name, energy, size, location in (
		("Key", 100000, 40, (85, -95, 155)),
		("Fill", 65000, 45, (-75, 90, 115)),
	):
		light_data = bpy.data.lights.new(name, "AREA")
		light_data.energy = energy
		light_data.shape = "DISK"
		light_data.size = size
		light = bpy.data.objects.new(name, light_data)
		scene.collection.objects.link(light)
		light.location = location
		look_at(light, (0, 0, 50))
	camera_data = bpy.data.cameras.new("WheelchairCamera")
	camera = bpy.data.objects.new("WheelchairCamera", camera_data)
	scene.collection.objects.link(camera)
	scene.camera = camera
	camera.location = (145, -175, 105)
	camera.data.type = "ORTHO"
	camera.data.ortho_scale = max(maximum.z - minimum.z, maximum.x - minimum.x) * 1.25
	look_at(camera, (0, 0, (minimum.z + maximum.z) * 0.5))
	scene.view_settings.look = "AgX - Medium High Contrast"
	scene.view_settings.exposure = 1
	bpy.ops.render.render(write_still=True)
	return ground


def create_armature(centres, caster_pivots):
	armature_data = bpy.data.armatures.new("wheelchair_skeleton")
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
		("SteerFL", "RotControl", Matrix.Translation(caster_pivots["L"])),
		("WheelFL", "SteerFL", Matrix.Translation(centres["WheelFL"])),
		("SteerFR", "RotControl", Matrix.Translation(caster_pivots["R"])),
		("WheelFR", "SteerFR", Matrix.Translation(centres["WheelFR"])),
		("WheelRL", "RotControl", Matrix.Translation(centres["WheelRL"])),
		("WheelRR", "RotControl", Matrix.Translation(centres["WheelRR"])),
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


def add_bound(armature, minimum, maximum):
	dimensions = maximum - minimum
	centre = (minimum + maximum) * 0.5
	bound = create_box("WheelchairBound", dimensions, centre)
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
			if path.endswith("wheelchair_d.dds"):
				block.textures[index] = "textures\\drivables\\wheelchair_d.dds"
			elif path.endswith("wheelchair_n.dds"):
				block.textures[index] = "textures\\drivables\\wheelchair_n.dds"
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
		raise RuntimeError("Bip01 is missing from the wheelchair skeleton")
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
	positions, faces, corner_normals, corner_uvs = read_dae(args.input)
	if len(positions) != 7126 or len(faces) != 8104:
		raise RuntimeError(f"source changed: {len(positions)} vertices, {len(faces)} triangles")
	components = welded_components(positions, faces)
	if len(components) != 72:
		raise RuntimeError(f"source changed: {len(components)} welded components")
	groups = component_groups(components)
	if set(face for values in groups.values() for face in values) != set(range(len(faces))):
		raise RuntimeError("component classification did not cover every face")
	ground_source = min(point[1] for point in positions)
	scale = REAR_WHEEL_RADIUS / (REAR_SOURCE_CENTRE.y - ground_source)
	def transform(value, normal):
		x, y, z = value[:3]
		if normal:
			return Vector((x, -z, y)).normalized()
		return Vector((x * scale, -z * scale, (y - ground_source) * scale))
	material = configure_material(args.diffuse, args.normal)
	meshes = {}
	for name, face_indices in groups.items():
		mesh = make_mesh(name, positions, faces, corner_normals, corner_uvs,
			face_indices, transform)
		mesh.data.materials.append(material)
		meshes[name] = mesh
	caster_pivots = {side: align_caster(meshes, side) for side in ("L", "R")}
	minimum, maximum = world_bounds(list(meshes.values()))
	centres = {
		"WheelFL": object_centre(meshes["WheelchairCasterL"]),
		"WheelFR": object_centre(meshes["WheelchairCasterR"]),
		"WheelRL": Vector((REAR_SOURCE_CENTRE.x * scale,
			-REAR_SOURCE_CENTRE.z * scale,
			(REAR_SOURCE_CENTRE.y - ground_source) * scale)),
		"WheelRR": Vector((REAR_SOURCE_CENTRE.x * scale,
			REAR_SOURCE_CENTRE.z * scale,
			(REAR_SOURCE_CENTRE.y - ground_source) * scale)),
	}
	centres["WheelRL"].y = object_centre(meshes["WheelchairWheelL"]).y
	centres["WheelRR"].y = object_centre(meshes["WheelchairWheelR"]).y
	ground = configure_preview(minimum, maximum, args.preview)
	for side in ("L", "R"):
		pivot = caster_pivots[side]
		centre = centres[f"WheelF{side}"]
		steer = Matrix.Translation(pivot) @ Matrix.Rotation(math.radians(20), 4, "Z") @ Matrix.Translation(-pivot)
		spin = Matrix.Translation(centre) @ Matrix.Rotation(
			math.radians(32 if side == "L" else -32), 4, "Y") @ Matrix.Translation(-centre)
		meshes[f"WheelchairCasterFork{side}"].matrix_world = steer
		meshes[f"WheelchairCaster{side}"].matrix_world = steer @ spin
	for side in ("L", "R"):
		centre = centres[f"WheelR{side}"]
		meshes[f"WheelchairWheel{side}"].matrix_world = Matrix.Translation(centre) @ Matrix.Rotation(
			math.radians(32 if side == "L" else -32), 4, "Y") @ Matrix.Translation(-centre)
	scene.render.filepath = args.controls_preview
	bpy.ops.render.render(write_still=True)
	for obj in meshes.values():
		obj.matrix_world = Matrix.Identity(4)
	ground.hide_render = True
	armature = create_armature(centres, caster_pivots)
	for name, bone_name in COMPONENT_BONES.items():
		skin_mesh(meshes[name], armature, bone_name)
	bound = add_bound(armature, minimum, maximum)
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	old_name = armature.name
	old_node_type = armature.nif_object.nodetype
	old_bsx_flags = armature.nif_object.bsxflags
	armature.name = "wheelchair"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for obj in meshes.values():
		obj.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *meshes.values()])
	patch_body(args.body)
	align_actor_skeleton(args.skeleton)
	armature.name = old_name
	armature.nif_object.nodetype = old_node_type
	armature.nif_object.bsxflags = old_bsx_flags
	mesh_report = {}
	for name, obj in meshes.items():
		obj.data.calc_loop_triangles()
		mesh_report[name] = {
			"vertices": len(obj.data.vertices),
			"triangles": len(obj.data.loop_triangles),
			"bone": COMPONENT_BONES[name],
		}
	report = {
		"source": args.input,
		"source_vertices": len(positions),
		"source_triangles": len(faces),
		"welded_components": len(components),
		"scale": scale,
		"rear_wheel_radius": REAR_WHEEL_RADIUS,
		"front_wheel_radius": sum(max(meshes[name].dimensions.z, meshes[name].dimensions.x) * 0.5
			for name in ("WheelchairCasterL", "WheelchairCasterR")) * 0.5,
		"centres": {name: list(value) for name, value in centres.items()},
		"caster_pivots": {side: list(value) for side, value in caster_pivots.items()},
		"caster_alignment_degrees": CASTER_ALIGNMENT_DEGREES,
		"bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"dimensions": list(maximum - minimum),
		"meshes": mesh_report,
		"bones": [bone.name for bone in armature.data.bones],
		"component_groups": {
			"caster_left": sorted(CASTER_LEFT),
			"caster_right": sorted(CASTER_RIGHT),
			"caster_fork_left": sorted(CASTER_FORK_LEFT),
			"caster_fork_right": sorted(CASTER_FORK_RIGHT),
			"rear_left": sorted(REAR_LEFT),
			"rear_right": sorted(REAR_RIGHT),
		},
		"skeleton": args.skeleton,
		"body": args.body,
	}
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
