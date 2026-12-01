import argparse
import colorsys
import json
import math
import os
import sys

import bpy
import bmesh
import numpy as np
from bpy_extras.io_utils import axis_conversion
from mathutils import Matrix, Vector


SOURCE_VERTICES = 151598
SOURCE_TRIANGLES = 274283
TARGET_HEIGHT = 72.0
TARGET_TRIANGLES = 12000
RED_FRACTION = 0.90
BOX_CUTOFF_X = 0.50
SEAT = Vector((-8.0, 0.0, 53.0))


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


def world_bounds(obj):
	points = [obj.matrix_world @ vertex.co for vertex in obj.data.vertices]
	minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
	maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
	return minimum, maximum


def source_contract(obj):
	obj.data.calc_loop_triangles()
	vertices = len(obj.data.vertices)
	triangles = len(obj.data.loop_triangles)
	if vertices != SOURCE_VERTICES or triangles != SOURCE_TRIANGLES:
		raise RuntimeError(f"source changed: {vertices} vertices, {triangles} triangles")
	if any(len(polygon.vertices) != 3 for polygon in obj.data.polygons):
		raise RuntimeError("source is no longer triangulated")
	return vertices, triangles


def pixel_data(image):
	width, height = image.size
	pixels = np.empty(width * height * 4, dtype=np.float32)
	image.pixels.foreach_get(pixels)
	return pixels.reshape((height, width, 4)), width, height


def red_at(pixels, width, height, uv):
	x = min(width - 1, max(0, int((uv.x % 1.0) * (width - 1))))
	y = min(height - 1, max(0, int((uv.y % 1.0) * (height - 1))))
	r, g, b = pixels[y, x, :3]
	hue, saturation, value = colorsys.rgb_to_hsv(float(r), float(g), float(b))
	return value > 0.20 and saturation > 0.20 and (hue < 0.095 or hue > 0.94)


def classify_source(obj):
	mesh = obj.data
	uv_layer = mesh.uv_layers.active
	if uv_layer is None:
		raise RuntimeError("source has no active UV layer")
	parent = list(range(len(mesh.vertices)))
	rank = [0] * len(parent)

	def find(value):
		while parent[value] != value:
			parent[value] = parent[parent[value]]
			value = parent[value]
		return value

	def union(left, right):
		left, right = find(left), find(right)
		if left == right:
			return
		if rank[left] < rank[right]:
			left, right = right, left
		parent[right] = left
		if rank[left] == rank[right]:
			rank[left] += 1

	for polygon in mesh.polygons:
		a, b, c = polygon.vertices
		union(a, b)
		union(a, c)
	image = max((image for image in bpy.data.images if image.size[0] > 0),
		key=lambda item: item.size[0] * item.size[1])
	pixels, width, height = pixel_data(image)
	components = {}
	for polygon in mesh.polygons:
		root = find(polygon.vertices[0])
		component = components.setdefault(root, {
			"faces": [], "vertices": set(), "red": 0,
			"minimum": Vector((math.inf, math.inf, math.inf)),
			"maximum": Vector((-math.inf, -math.inf, -math.inf)),
		})
		component["faces"].append(polygon.index)
		component["vertices"].update(polygon.vertices)
		uv = sum((uv_layer.data[index].uv for index in polygon.loop_indices), Vector((0, 0))) / 3.0
		component["red"] += int(red_at(pixels, width, height, uv))
	for component in components.values():
		for index in component["vertices"]:
			point = mesh.vertices[index].co
			for axis in range(3):
				component["minimum"][axis] = min(component["minimum"][axis], point[axis])
				component["maximum"][axis] = max(component["maximum"][axis], point[axis])
		component["red_fraction"] = component["red"] / len(component["faces"])
		component["keep"] = (component["red_fraction"] >= RED_FRACTION
			and component["maximum"].x <= BOX_CUTOFF_X)
	retained = [component for component in components.values() if component["keep"]]
	retained_faces = {face for component in retained for face in component["faces"]}
	retained_triangles = len(retained_faces)
	if len(components) != 297 or len(retained) != 219 or retained_triangles != 221473:
		raise RuntimeError("hopper extraction contract changed: "
			f"{len(components)} components, {len(retained)} retained, "
			f"{retained_triangles} triangles")
	return components, retained, retained_faces


def extract_hopper(obj, retained_faces):
	mesh = obj.data
	bm = bmesh.new()
	bm.from_mesh(mesh)
	bm.faces.ensure_lookup_table()
	bmesh.ops.delete(bm, geom=[face for face in bm.faces if face.index not in retained_faces],
		context="FACES")
	bmesh.ops.delete(bm, geom=[vertex for vertex in bm.verts if not vertex.link_faces],
		context="VERTS")
	bmesh.ops.remove_doubles(bm, verts=list(bm.verts), dist=0.0005)
	bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
	bm.to_mesh(mesh)
	bm.free()
	obj.data.update()
	if not obj.data.polygons:
		raise RuntimeError("hopper extraction produced an empty mesh")


def repair_ball_holes(obj):
	mesh = obj.data
	bm = bmesh.new()
	bm.from_mesh(mesh)
	boundary = [edge for edge in bm.edges if edge.is_boundary]
	pending = set(boundary)
	loops = []
	while pending:
		start = pending.pop()
		component = [start]
		vertices = set(start.verts)
		queue = [start]
		while queue:
			edge = queue.pop()
			for vertex in edge.verts:
				for linked in vertex.link_edges:
					if linked in pending and linked.is_boundary:
						pending.remove(linked)
						queue.append(linked)
						component.append(linked)
						vertices.update(linked.verts)
		loops.append((component, vertices))
	loops.sort(key=lambda item: (
		min(vertex.co.z for vertex in item[1]),
		max(vertex.co.z for vertex in item[1]),
		len(item[0]),
	))
	minimum = min(vertex.co.z for vertex in bm.verts)
	maximum = max(vertex.co.z for vertex in bm.verts)
	cutoff = minimum + (maximum - minimum) * 0.68
	repair = [component for component, vertices in loops
		if max(vertex.co.z for vertex in vertices) < cutoff]
	if not repair:
		bm.free()
		raise RuntimeError("the packaging cutout was not found")
	new_faces = []
	for component in repair:
		result = bmesh.ops.holes_fill(bm, edges=component, sides=0)
		new_faces.extend(result.get("faces", []))
	if new_faces:
		bmesh.ops.triangulate(bm, faces=new_faces)
	bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
	details = [{
		"edges": len(component),
		"minimum_z": min(vertex.co.z for vertex in vertices),
		"maximum_z": max(vertex.co.z for vertex in vertices),
	} for component, vertices in loops]
	bm.to_mesh(mesh)
	bm.free()
	mesh.update()
	return details, len(repair), len(new_faces)


def orient_and_scale(obj):
	minimum, maximum = world_bounds(obj)
	height = maximum.z - minimum.z
	high = np.array([[vertex.co.x, vertex.co.y]
		for vertex in obj.data.vertices if vertex.co.z > minimum.z + height * 0.76])
	if len(high) < 100:
		raise RuntimeError("could not identify the hopper handle")
	covariance = np.cov(high - high.mean(axis=0), rowvar=False)
	values, vectors = np.linalg.eigh(covariance)
	lateral = vectors[:, int(np.argmax(values))]
	angle = math.atan2(float(lateral[1]), float(lateral[0]))
	rotation = Matrix.Rotation(math.pi * 0.5 - angle, 4, "Z")
	obj.data.transform(rotation)
	minimum, maximum = world_bounds(obj)
	sphere_points = [vertex.co for vertex in obj.data.vertices
		if vertex.co.z < minimum.z + (maximum.z - minimum.z) * 0.70]
	centre_x = (min(point.x for point in sphere_points) + max(point.x for point in sphere_points)) * 0.5
	centre_y = (min(point.y for point in sphere_points) + max(point.y for point in sphere_points)) * 0.5
	scale = TARGET_HEIGHT / (maximum.z - minimum.z)
	transform = Matrix.Scale(scale, 4) @ Matrix.Translation((-centre_x, -centre_y, -minimum.z))
	obj.data.transform(transform)
	obj.data.update()
	return scale, math.degrees(math.pi * 0.5 - angle)


def add_inner_ball(obj):
	points = np.array([list(vertex.co) for vertex in obj.data.vertices
		if 3.0 < vertex.co.z < TARGET_HEIGHT * 0.70], dtype=np.float64)
	left = np.column_stack((points * 2.0, np.ones(len(points))))
	right = np.sum(points * points, axis=1)
	solution, _, _, _ = np.linalg.lstsq(left, right, rcond=None)
	centre = Vector(tuple(solution[:3]))
	radius = math.sqrt(float(np.dot(solution[:3], solution[:3]) + solution[3]))
	bpy.ops.mesh.primitive_uv_sphere_add(segments=48, ring_count=24,
		radius=radius - 0.45, location=centre)
	liner = bpy.context.object
	liner.name = "HopperInnerLiner"
	for polygon in liner.data.polygons:
		polygon.use_smooth = True
	select_only([obj, liner], obj)
	bpy.ops.object.join()
	return centre, radius


def decimate(obj):
	obj.data.calc_loop_triangles()
	before = len(obj.data.loop_triangles)
	modifier = obj.modifiers.new("GameMesh", "DECIMATE")
	modifier.decimate_type = "COLLAPSE"
	modifier.ratio = min(1.0, TARGET_TRIANGLES / before)
	modifier.use_collapse_triangulate = True
	select_only([obj], obj)
	bpy.ops.object.modifier_apply(modifier=modifier.name)
	triangulate = obj.modifiers.new("Triangulate", "TRIANGULATE")
	select_only([obj], obj)
	bpy.ops.object.modifier_apply(modifier=triangulate.name)
	for polygon in obj.data.polygons:
		polygon.use_smooth = True
	obj.data.calc_loop_triangles()
	return before, len(obj.data.loop_triangles)


def assign_spherical_uv(obj, centre):
	mesh = obj.data
	while mesh.uv_layers:
		mesh.uv_layers.remove(mesh.uv_layers[0])
	uv_layer = mesh.uv_layers.new(name="HopperUV")
	for polygon in mesh.polygons:
		values = []
		for loop_index in polygon.loop_indices:
			point = mesh.vertices[mesh.loops[loop_index].vertex_index].co - centre
			length = max(point.length, 0.0001)
			u = math.atan2(point.y, point.x) / (2.0 * math.pi) + 0.5
			v = math.asin(max(-1.0, min(1.0, point.z / length))) / math.pi + 0.5
			values.append((loop_index, u, v))
		if max(value[1] for value in values) - min(value[1] for value in values) > 0.5:
			values = [(index, u + 1.0 if u < 0.5 else u, v)
				for index, u, v in values]
		for loop_index, u, v in values:
			uv_layer.data[loop_index].uv = (u, v)
	mesh.update()


def configure_material(diffuse_path, normal_path):
	material = bpy.data.materials.new("hopper")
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
	shader.inputs["Roughness"].default_value = 0.76
	shader.inputs["Specular IOR Level"].default_value = 0.20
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
		create_segment("RiderTorso", SEAT + Vector((-1, 0, 2)), SEAT + Vector((-7, 0, 34)), 17),
		create_segment("RiderNeck", SEAT + Vector((-7, 0, 34)), SEAT + Vector((-8, 0, 42)), 8),
		create_segment("RiderLeftThigh", SEAT + Vector((0, 6, 2)), (2, 31, 35), 8),
		create_segment("RiderLeftCalf", (2, 31, 35), (18, 31, 10), 7),
		create_segment("RiderRightThigh", SEAT + Vector((0, -6, 2)), (2, -31, 35), 8),
		create_segment("RiderRightCalf", (2, -31, 35), (18, -31, 10), 7),
		create_segment("RiderLeftUpperArm", SEAT + Vector((-5, 8, 29)), (5, 17, 65), 6),
		create_segment("RiderLeftForearm", (5, 17, 65), (17, 9, 66), 5),
		create_segment("RiderRightUpperArm", SEAT + Vector((-5, -8, 29)), (5, -17, 65), 6),
		create_segment("RiderRightForearm", (5, -17, 65), (17, -9, 66), 5),
	]
	bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=7, location=SEAT + Vector((-8, 0, 50)))
	parts.append(bpy.context.object)
	select_only(parts, parts[0])
	bpy.ops.object.join()
	rider = bpy.context.view_layer.objects.active
	rider.name = "HopperRiderPreview"
	material = bpy.data.materials.new("HopperRiderPreviewMaterial")
	material.diffuse_color = (0.12, 0.18, 0.24, 1)
	rider.data.materials.append(material)
	return rider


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
	scene.world = bpy.data.worlds.new("HopperWorld")
	scene.world.use_nodes = True
	scene.world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.035, 0.035, 0.035, 1)
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.8
	bpy.ops.mesh.primitive_plane_add(size=220, location=(0, 0, -0.1))
	ground = bpy.context.object
	ground.name = "PreviewGround"
	ground_material = bpy.data.materials.new("PreviewGroundMaterial")
	ground_material.diffuse_color = (0.07, 0.07, 0.07, 1)
	ground.data.materials.append(ground_material)
	for name, energy, size, location in (
		("Key", 105000, 40, (90, -100, 145)),
		("Fill", 60000, 45, (-70, 85, 105)),
	):
		light_data = bpy.data.lights.new(name, "AREA")
		light_data.energy = energy
		light_data.shape = "DISK"
		light_data.size = size
		light = bpy.data.objects.new(name, light_data)
		scene.collection.objects.link(light)
		light.location = location
		look_at(light, (0, 0, 48))
	camera_data = bpy.data.cameras.new("HopperCamera")
	camera = bpy.data.objects.new("HopperCamera", camera_data)
	scene.collection.objects.link(camera)
	scene.camera = camera
	camera.location = (125, -145, 95)
	camera.data.type = "ORTHO"
	camera.data.ortho_scale = 118
	look_at(camera, (0, 0, 45))
	scene.view_settings.look = "AgX - Medium High Contrast"
	scene.view_settings.exposure = 1
	bpy.ops.render.render(write_still=True)
	return ground


def create_armature():
	armature_data = bpy.data.armatures.new("hopper_skeleton")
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
		("HopperSeat", "RotControl", Matrix.Translation(SEAT)),
		("HopperContact", "RotControl", Matrix.Translation((0, 0, 1))),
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


def add_bound(armature, obj):
	minimum, maximum = world_bounds(obj)
	body_top = TARGET_HEIGHT * 0.78
	dimensions = Vector((maximum.x - minimum.x, maximum.y - minimum.y, body_top))
	centre = Vector(((minimum.x + maximum.x) * 0.5, (minimum.y + maximum.y) * 0.5, body_top * 0.5))
	bound = create_box("HopperBound", dimensions, centre)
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
	for block in blocks:
		if not isinstance(block, NifClasses.BSShaderTextureSet):
			continue
		for index, texture in enumerate(block.textures):
			path = str(texture).lower()
			if path.endswith("hopper_d.dds"):
				block.textures[index] = "textures\\drivables\\hopper_d.dds"
			elif path.endswith("hopper_n.dds"):
				block.textures[index] = "textures\\drivables\\hopper_n.dds"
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
		raise RuntimeError("Bip01 is missing from the hopper skeleton")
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
	bpy.ops.import_scene.gltf(filepath=args.input)
	meshes = [obj for obj in scene.objects if obj.type == "MESH"]
	if len(meshes) != 1:
		raise RuntimeError(f"source has {len(meshes)} mesh objects, expected one")
	hopper = meshes[0]
	hopper.data.transform(hopper.matrix_world)
	hopper.matrix_world = Matrix.Identity(4)
	source_vertices, source_triangles = source_contract(hopper)
	components, retained, retained_faces = classify_source(hopper)
	extract_hopper(hopper, retained_faces)
	boundary_loops, repaired_holes, repair_faces = repair_ball_holes(hopper)
	scale, rotation_degrees = orient_and_scale(hopper)
	ball_centre, ball_radius = add_inner_ball(hopper)
	pre_decimate_triangles, output_triangles = decimate(hopper)
	assign_spherical_uv(hopper, ball_centre)
	hopper.name = "HopperBody"
	hopper.data.name = "HopperBody_Mesh"
	hopper.nif_object.flags = 0x8000E
	hopper.data.materials.clear()
	hopper.data.materials.append(configure_material(args.diffuse, args.normal))
	minimum, maximum = world_bounds(hopper)
	ground = configure_preview(args.preview)
	rider = create_rider_preview()
	scene.render.filepath = args.controls_preview
	bpy.ops.render.render(write_still=True)
	rider.hide_render = True
	ground.hide_render = True
	armature = create_armature()
	skin_mesh(hopper, armature)
	bound, bound_dimensions, bound_centre = add_bound(armature, hopper)
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	old_name = armature.name
	old_node_type = armature.nif_object.nodetype
	old_bsx_flags = armature.nif_object.bsxflags
	armature.name = "hopper"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	hopper.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, hopper])
	patch_body(args.body)
	align_actor_skeleton(args.skeleton)
	armature.name = old_name
	armature.nif_object.nodetype = old_node_type
	armature.nif_object.bsxflags = old_bsx_flags
	report = {
		"source": args.input,
		"source_vertices": source_vertices,
		"source_triangles": source_triangles,
		"source_components": len(components),
		"retained_components": len(retained),
		"retained_source_triangles": len(retained_faces),
		"boundary_loops": boundary_loops,
		"repaired_holes": repaired_holes,
		"repair_faces": repair_faces,
		"welded_triangles": pre_decimate_triangles,
		"output_vertices": len(hopper.data.vertices),
		"output_triangles": output_triangles,
		"scale": scale,
		"rotation_degrees": rotation_degrees,
		"ball_centre": list(ball_centre),
		"ball_radius": ball_radius,
		"bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"dimensions": list(maximum - minimum),
		"seat": list(SEAT),
		"bound": {"dimensions": list(bound_dimensions), "centre": list(bound_centre)},
		"bones": [bone.name for bone in armature.data.bones],
		"skeleton": args.skeleton,
		"body": args.body,
	}
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
