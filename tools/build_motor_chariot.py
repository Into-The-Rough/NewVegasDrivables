import argparse
import json
import math
import os
import sys

import bpy
from bpy_extras.io_utils import axis_conversion
from mathutils import Matrix, Vector


VANILLA_MATERIALS = {"motorcycle", "skull", "brahmin", "rail", "wood"}
MOTO_ENV_TEXTURES = ("textures\\effects\\shinydull_e.dds",
	"textures\\drivables\\motorcycle\\fallout_moto_m.dds")
MOTO_ENV_SCALE = 0.8
STEER_PREVIEW_DEGREES = 20.0
SPIN_PREVIEW_DEGREES = 32.0


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--conversion-report", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--vanilla-textures", required=True)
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


def configure_material(key, diffuse_path, normal_path):
	material = bpy.data.materials.new(f"motor_chariot_{key}")
	material.use_nodes = True
	material.use_backface_culling = key != "brahmin"
	nodes = material.node_tree.nodes
	nodes.clear()
	output = nodes.new("ShaderNodeOutputMaterial")
	shader = nodes.new("ShaderNodeBsdfPrincipled")
	diffuse = nodes.new("ShaderNodeTexImage")
	diffuse.name = "Diffuse"
	diffuse.image = bpy.data.images.load(diffuse_path, check_existing=True)
	shader.inputs["Roughness"].default_value = 0.62
	shader.inputs["Specular IOR Level"].default_value = 0.30 if key != "wood" else 0.1
	links = material.node_tree.links
	links.new(diffuse.outputs["Color"], shader.inputs["Base Color"])
	if normal_path:
		normal = nodes.new("ShaderNodeTexImage")
		normal.name = "Normal"
		normal.image = bpy.data.images.load(normal_path, check_existing=True)
		normal.image.colorspace_settings.name = "Non-Color"
		normal_map = nodes.new("ShaderNodeNormalMap")
		links.new(normal.outputs["Color"], normal_map.inputs["Color"])
		links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])
		links.new(normal.outputs["Color"], shader.inputs[5])
	links.new(shader.outputs["BSDF"], output.inputs["Surface"])
	material.nif_shader.bs_shadertype = "BSShaderPPLightingProperty"
	material.nif_shader.specular = key != "wood"
	material.nif_shader.remappable_textures = True
	material.nif_shader.z_buffer_test = True
	material.nif_shader.z_buffer_write = True
	if key == "brahmin":
		material.nif_alpha.use_alpha = True
		material.nif_alpha.enable_blending = True
		material.nif_alpha.enable_testing = True
		links.new(diffuse.outputs["Alpha"], shader.inputs["Alpha"])
		if hasattr(material, "surface_render_method"):
			material.surface_render_method = "DITHERED"
	return material


def material_paths(key, conversion, textures, vanilla_textures):
	diffuse, normal = conversion["materials"][key]
	if key in VANILLA_MATERIALS:
		diffuse_path = os.path.join(vanilla_textures, os.path.basename(diffuse.replace("\\", "/")))
		normal_path = os.path.join(vanilla_textures, os.path.basename(normal.replace("\\", "/")))
	else:
		prefix = "textures\\drivables\\"
		diffuse_path = os.path.join(textures, diffuse[len(prefix):].replace("\\", os.sep))
		normal_path = os.path.join(textures, normal[len(prefix):].replace("\\", os.sep))
	if not os.path.isfile(diffuse_path):
		raise RuntimeError(f"missing diffuse texture {diffuse_path}")
	if not os.path.isfile(normal_path):
		normal_path = None
	return diffuse_path, normal_path


def prepare_meshes(input_path, conversion, textures, vanilla_textures):
	bpy.ops.wm.obj_import(filepath=input_path, forward_axis="NEGATIVE_Y", up_axis="Z")
	meshes = {obj.name: obj for obj in bpy.context.scene.objects if obj.type == "MESH"}
	expected = conversion["objects"]
	if set(meshes) != set(expected):
		raise RuntimeError(f"obj objects {sorted(meshes)} differ from the conversion report")
	materials = {}
	for name, obj in meshes.items():
		#the importer parks its axis conversion on the object, the vertex data is raw
		obj.matrix_world = Matrix.Identity(4)
		obj.data.calc_loop_triangles()
		if len(obj.data.loop_triangles) != expected[name]["triangles"]:
			raise RuntimeError(f"{name} has {len(obj.data.loop_triangles)} triangles, "
				f"expected {expected[name]['triangles']}")
		key = expected[name]["material"]
		if key not in materials:
			diffuse_path, normal_path = material_paths(key, conversion, textures, vanilla_textures)
			materials[key] = configure_material(key, diffuse_path, normal_path)
		obj.data.materials.clear()
		obj.data.materials.append(materials[key])
		obj.nif_object.flags = 0x8000E
	return meshes, materials


def bone_of(name):
	return name.split("_")[0]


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
	scene.render.resolution_x = 1600
	scene.render.resolution_y = 900
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.render.filepath = output
	scene.world = bpy.data.worlds.new("MotorChariotWorld")
	scene.world.use_nodes = True
	scene.world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.035, 0.035, 0.035, 1)
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.8
	centre = (minimum + maximum) * 0.5
	bpy.ops.mesh.primitive_plane_add(size=900, location=(centre.x, 0, -0.1))
	ground = bpy.context.object
	ground.name = "PreviewGround"
	ground_material = bpy.data.materials.new("PreviewGroundMaterial")
	ground_material.diffuse_color = (0.07, 0.07, 0.07, 1)
	ground.data.materials.append(ground_material)
	for name, energy, size, location in (
		("Key", 900000, 120, (centre.x + 260, -420, 420)),
		("Fill", 500000, 150, (centre.x - 300, 380, 300)),
	):
		light_data = bpy.data.lights.new(name, "AREA")
		light_data.energy = energy
		light_data.shape = "DISK"
		light_data.size = size
		light = bpy.data.objects.new(name, light_data)
		scene.collection.objects.link(light)
		light.location = location
		look_at(light, (centre.x, 0, 45))
	camera_data = bpy.data.cameras.new("MotorChariotCamera")
	camera = bpy.data.objects.new("MotorChariotCamera", camera_data)
	scene.collection.objects.link(camera)
	scene.camera = camera
	camera.location = (centre.x + 380, -520, 260)
	camera.data.type = "ORTHO"
	camera.data.ortho_scale = (maximum.x - minimum.x) * 1.25
	look_at(camera, (centre.x, 0, 45))
	scene.view_settings.look = "AgX - Medium High Contrast"
	scene.view_settings.exposure = 1
	bpy.ops.render.render(write_still=True)
	return ground


def steer_matrix(axis):
	#local z runs up the raked steering axis, y stays the lateral axle direction
	z = Vector(axis["direction"]).normalized()
	y = Vector((0.0, 1.0, 0.0))
	x = y.cross(z).normalized()
	matrix = Matrix.Identity(4)
	for column, vector in enumerate((x, y, z)):
		for row in range(3):
			matrix[row][column] = vector[row]
	matrix.translation = Vector(axis["point"])
	return matrix


def pose_controls(meshes, centres, steer_axes):
	for name, obj in meshes.items():
		bone = bone_of(name)
		if not (bone.startswith("Wheel") or bone.startswith("Steer")):
			continue
		wheel = bone if bone.startswith("Wheel") else "Wheel" + bone[5:]
		centre = Vector(centres[wheel])
		steer = Matrix.Identity(4)
		if wheel in ("WheelFL", "WheelFR"):
			axis = steer_axes[wheel[-1]]
			steer = Matrix.Translation(Vector(axis["point"])) \
				@ Matrix.Rotation(math.radians(STEER_PREVIEW_DEGREES), 4, Vector(axis["direction"])) \
				@ Matrix.Translation(-Vector(axis["point"]))
		spin = Matrix.Identity(4)
		if bone.startswith("Wheel"):
			sign = 1 if wheel.endswith("L") else -1
			spin = Matrix.Translation(centre) \
				@ Matrix.Rotation(math.radians(sign * SPIN_PREVIEW_DEGREES), 4, "Y") \
				@ Matrix.Translation(-centre)
		obj.matrix_world = steer @ spin


def create_armature(centres, rider, steer_axes, targets):
	armature_data = bpy.data.armatures.new("motor_chariot_skeleton")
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
	translate = lambda name: Matrix.Translation(Vector(centres[name]))
	bones = [
		("Bip01", None, Matrix.Rotation(math.radians(-90), 4, "Z")),
		("Base", "Bip01", identity),
		("RotControl", "Base", identity),
		("Body", "RotControl", identity),
		("SteerAlignL", "RotControl", steer_matrix(steer_axes["L"])),
		("SteerFL", "SteerAlignL", steer_matrix(steer_axes["L"])),
		("WheelFL", "SteerFL", translate("WheelFL")),
		("SteerAlignR", "RotControl", steer_matrix(steer_axes["R"])),
		("SteerFR", "SteerAlignR", steer_matrix(steer_axes["R"])),
		("WheelFR", "SteerFR", translate("WheelFR")),
		("WheelRL", "RotControl", translate("WheelRL")),
		("WheelRR", "RotControl", translate("WheelRR")),
		("WheelR2L", "RotControl", translate("WheelR2L")),
		("WheelR2R", "RotControl", translate("WheelR2R")),
		("ChariotStand", "RotControl",
			Matrix.Translation((rider["x"], rider["y"], rider["deck_z"]))),
	]
	for name, key in (("ChariotPelvis", "pelvis"), ("ChariotGripL", "grip_l"),
			("ChariotGripR", "grip_r"), ("ChariotFootL", "foot_l"), ("ChariotFootR", "foot_r")):
		bones.append((name, "RotControl", Matrix.Translation(Vector(targets[key]))))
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
	#BSBound lives in actor space, y forward, so the vehicle's x extent becomes y
	actor_minimum = Vector((minimum.y, minimum.x, minimum.z))
	actor_maximum = Vector((maximum.y, maximum.x, maximum.z))
	dimensions = actor_maximum - actor_minimum
	centre = (actor_minimum + actor_maximum) * 0.5
	bound = create_box("MotorChariotBound", dimensions, centre)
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


def patch_body(filepath, conversion):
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
	engine_paths = {}
	normal_for = {}
	for diffuse, normal in conversion["materials"].values():
		engine_paths[os.path.basename(diffuse.replace("\\", "/")).lower()] = diffuse
		engine_paths[os.path.basename(normal.replace("\\", "/")).lower()] = normal
		normal_for[diffuse] = normal
	for block in blocks:
		if not isinstance(block, NifClasses.BSShaderTextureSet):
			continue
		for index, texture in enumerate(block.textures):
			name = os.path.basename(str(texture).replace("\\", "/")).lower()
			if name:
				if name not in engine_paths:
					raise RuntimeError(f"unexpected texture {texture}")
				block.textures[index] = engine_paths[name]
		if block.textures[0] and not str(block.textures[1]):
			block.textures[1] = normal_for[str(block.textures[0])]
	brahmin = conversion["materials"]["brahmin"][0]
	moto = conversion["materials"]["moto"][0]
	for block in blocks:
		if not isinstance(block, NifClasses.NiTriBasedGeom):
			continue
		properties = list(block.properties)
		shaders = [prop for prop in properties
			if isinstance(prop, NifClasses.BSShaderPPLightingProperty)]
		textures = [prop.texture_set for prop in shaders]
		if textures and str(textures[0].textures[0]) == moto:
			#the donor wheels keep the motorcycle's environment-mapped finish, cube map in
			#slot 4 and mask in slot 5 as the motorcycle carries them
			textures[0].textures[4], textures[0].textures[5] = MOTO_ENV_TEXTURES
			shaders[0].shader_flags = 0x82000080
			shaders[0].environment_map_scale = MOTO_ENV_SCALE
			continue
		if not textures or str(textures[0].textures[0]) != brahmin:
			continue
		alpha = [prop for prop in properties if isinstance(prop, NifClasses.NiAlphaProperty)]
		if len(alpha) != 1:
			raise RuntimeError("brahmin ornament lost its alpha property")
		#vanilla brahmin: blend plus test, threshold 80
		alpha[0].flags = 4844
		alpha[0].threshold = 80
		stencil = [prop for prop in properties if isinstance(prop, NifClasses.NiStencilProperty)]
		if len(stencil) != 1:
			raise RuntimeError("brahmin ornament lost its stencil property")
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
		raise RuntimeError("Bip01 is missing from the motor chariot skeleton")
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
	with open(args.conversion_report, encoding="utf-8") as stream:
		conversion = json.load(stream)
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0
	meshes, materials = prepare_meshes(args.input, conversion, args.textures,
		args.vanilla_textures)
	minimum, maximum = world_bounds(list(meshes.values()))
	for axis in range(3):
		if abs(minimum[axis] - conversion["bounds"]["minimum"][axis]) > 0.05 \
				or abs(maximum[axis] - conversion["bounds"]["maximum"][axis]) > 0.05:
			raise RuntimeError("imported bounds differ from the conversion report")
	centres = conversion["wheel_centres"]
	steer_axes = conversion["steer_axes"]
	ground = configure_preview(minimum, maximum, args.preview)
	pose_controls(meshes, centres, steer_axes)
	scene.render.filepath = args.controls_preview
	bpy.ops.render.render(write_still=True)
	for obj in meshes.values():
		obj.matrix_world = Matrix.Identity(4)
	ground.hide_render = True
	armature = create_armature(centres, conversion["rider"], steer_axes, conversion["rider_targets"])
	for name, obj in meshes.items():
		skin_mesh(obj, armature, bone_of(name))
	bound, bound_dimensions, bound_centre = add_bound(armature, minimum, maximum)
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	old_name = armature.name
	old_node_type = armature.nif_object.nodetype
	old_bsx_flags = armature.nif_object.bsxflags
	armature.name = "motor_chariot"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for obj in meshes.values():
		obj.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *meshes.values()])
	patch_body(args.body, conversion)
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
			"bone": bone_of(name),
			"material": conversion["objects"][name]["material"],
		}
	report = {
		"source": args.input,
		"source_vertices": conversion["source_vertices"],
		"source_triangles": conversion["source_triangles"],
		"output_triangles": sum(item["triangles"] for item in mesh_report.values()),
		"wheel_centres": centres,
		"wheel_radii": conversion["wheel_radii"],
		"steer_axes": steer_axes,
		"rider": conversion["rider"],
		"rider_targets": conversion["rider_targets"],
		"rider_targets_left": conversion["rider_targets_left"],
		"rider_targets_right": conversion["rider_targets_right"],
		"reins": conversion["reins"],
		"bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"dimensions": list(maximum - minimum),
		"bound": {"dimensions": list(bound_dimensions), "centre": list(bound_centre)},
		"meshes": mesh_report,
		"bones": [bone.name for bone in armature.data.bones],
		"skeleton": args.skeleton,
		"body": args.body,
	}
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	try:
		main()
	except Exception:
		import traceback
		traceback.print_exc()
		os._exit(1)
