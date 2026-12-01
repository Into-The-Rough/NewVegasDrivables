import argparse
import json
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Quaternion, Vector


FNV_SCALE = 70.0
NIF_SCALE_CORRECTION = 1.0
MESHES = (
	"Horse Body",
	"Horse Eyes",
	"Horse Mane1",
	"Horse Tail",
	"Saddle",
	"Reins Head",
	"Tether Lead",
)
SOURCE_MESH_COUNTS = {
	"Horse Body": (4429, 4552),
	"Horse Eyes": (290, 288),
	"Horse Mane1": (1863, 1180),
	"Horse Tail": (2307, 1081),
	"Saddle": (4952, 8774),
	"Reins Head": (1126, 972),
	"Tether Lead": (64, 60),
}
ANIMATED_BONES = (
	"CG", "Pelvis", "Spine", "Spine1", "Spine2", "Neck", "Neck1",
	"Neck2", "Head", "Ear L", "Ear R", "Jaw",
	"L Clavicle", "L UpperArm", "L Forearm", "L Hand", "L Finger0",
	"R Clavicle", "R UpperArm", "R Forearm", "R Hand", "R Finger0",
	"L Thigh", "L Calf", "L HorseLink", "L Foot", "L Toe0",
	"R Thigh", "R Calf", "R HorseLink", "R Foot", "R Toe0",
	"Tail01", "Tail02", "Tail03", "Tail04", "Tail05",
)
SOCKETS = {
	"Saddle": ("Spine1", (0.0, -0.5242686, 1.5955515)),
	"MountPoint": ("Spine1", (0.0000025969, -0.5380122883, 0.8956864337)),
	"StirrupL": ("Spine1", (-0.3049981595, -0.4597128558, 0.9611604045)),
	"StirrupR": ("Spine1", (0.3260062493, -0.4636345731, 0.9652403303)),
}
UNITY_MOUNT_DATUM = {
	"mount_base_position": (0.0, 1.5955515, 0.5242686),
	"mount_base_rotation_xyzw": (0.009817393, 0.00000077486044,
		-0.0000018626453, -0.99995184),
	"mount_point_local": (0.0, -0.7, 0.0),
	"left_foot_ik_local": (-0.30500063, -0.6330002, -0.07699835),
	"right_foot_ik_local": (0.3260038, -0.6290004, -0.072998285),
}
MATERIALS = {
	"Horse Body": ("horse_body", "Horse Realistic/Horse4 Albedo Brown.png",
		"Horse Realistic/Horse4 Normal.png", False, 0.64, 0.28),
	"Horse Eyes": ("horse_eye", "Horse Realistic/Horse_Eye_Base_Color.png",
		"Horse Realistic/Horse_Eye_Normal.png", False, 0.20, 0.68),
	"Horse Mane1": ("horse_hair", "Mane/Mane T_D.png", "Mane/Mane T_N.png",
		True, 0.78, 0.18),
	"Horse Tail": ("horse_hair", "Mane/Mane T_D.png", "Mane/Mane T_N.png",
		True, 0.78, 0.18),
	"Saddle": ("horse_saddle", "Saddles/Saddle_AlbedoTransparency_2k.png",
		"Saddles/Saddle_Normal_2k.png", False, 0.68, 0.30),
	"Reins Head": ("horse_saddle", "Saddles/Saddle_AlbedoTransparency_2k.png",
		"Saddles/Saddle_Normal_2k.png", False, 0.68, 0.30),
	"Tether Lead": ("horse_saddle", "Saddles/Saddle_AlbedoTransparency_2k.png",
		"Saddles/Saddle_Normal_2k.png", False, 0.68, 0.30),
}
TEXTURE_PATHS = {
	"Horse Body": ("textures\\drivables\\hap_horse\\horse_body_d.dds",
		"textures\\drivables\\hap_horse\\horse_body_n.dds"),
	"Horse Eyes": ("textures\\drivables\\hap_horse\\horse_eye_d.dds",
		"textures\\drivables\\hap_horse\\horse_eye_n.dds"),
	"Horse Mane1": ("textures\\drivables\\hap_horse\\horse_hair_d.dds",
		"textures\\drivables\\hap_horse\\horse_hair_n.dds"),
	"Horse Tail": ("textures\\drivables\\hap_horse\\horse_hair_d.dds",
		"textures\\drivables\\hap_horse\\horse_hair_n.dds"),
	"Saddle": ("textures\\drivables\\hap_horse\\horse_saddle_d.dds",
		"textures\\drivables\\hap_horse\\horse_saddle_n.dds"),
	"Reins Head": ("textures\\drivables\\hap_horse\\horse_saddle_d.dds",
		"textures\\drivables\\hap_horse\\horse_saddle_n.dds"),
	"Tether Lead": ("textures\\drivables\\hap_horse\\horse_saddle_d.dds",
		"textures\\drivables\\hap_horse\\horse_saddle_n.dds"),
}
TEXTURE_PATCHES = {
	"horse4 albedo brown.dds": TEXTURE_PATHS["Horse Body"],
	"horse_eye_base_color.dds": TEXTURE_PATHS["Horse Eyes"],
	"mane t_d.dds": TEXTURE_PATHS["Horse Mane1"],
	"saddle_albedotransparency_2k.dds": TEXTURE_PATHS["Saddle"],
}


#extra clips ride the same bake. name: (sequence, loop, remove_root_planar,
#remove_root_vertical, close_endpoints). the assets script names the sources,
#the creature test names the destinations
EXTRA_CLIPS = {
	"gallop": ("HAP_Horse_Gallop_IP", True, True, False, None),
	"gallop_left": ("HAP_Horse_Gallop_Left_IP", True, True, False, None),
	"gallop_right": ("HAP_Horse_Gallop_Right_IP", True, True, False, None),
	"amble": ("HAP_Horse_Amble_IP", True, True, False, None),
	"trot_pace": ("HAP_Horse_Trot_Pace_IP", True, True, False, None),
	"walk_left_135": ("HAP_Horse_Walk_Left_135", False, True, False, False),
	"walk_right_135": ("HAP_Horse_Walk_Right_135", False, True, False, False),
	"walk_left_180": ("HAP_Horse_Walk_Left_180", False, True, False, False),
	"walk_right_180": ("HAP_Horse_Walk_Right_180", False, True, False, False),
	"trot_left_135": ("HAP_Horse_Trot_Left_135", False, True, False, False),
	"trot_right_135": ("HAP_Horse_Trot_Right_135", False, True, False, False),
	"canter_left_135": ("HAP_Horse_Canter_Left_135", False, True, False, False),
	"canter_right_135": ("HAP_Horse_Canter_Right_135", False, True, False, False),
	"turn_left_strafe": ("HAP_Horse_Turn_Left_Strafe", True, True, False, None),
	"turn_right_strafe": ("HAP_Horse_Turn_Right_Strafe", True, True, False, None),
	"turn_neigh_left": ("HAP_Horse_Turn_Neigh_Left", False, True, False, False),
	"turn_neigh_right": ("HAP_Horse_Turn_Neigh_Right", False, True, False, False),
	"walk_start": ("HAP_Horse_Walk_Start", False, True, False, False),
	"walk_end_left": ("HAP_Horse_Walk_End_Left", False, True, False, False),
	"walk_end_right": ("HAP_Horse_Walk_End_Right", False, True, False, False),
	"walk_up": ("HAP_Horse_Walk_Up_IP", True, True, False, None),
	"walk_down": ("HAP_Horse_Walk_Down_IP", True, True, False, None),
	"idle_incline_decline": ("HAP_Horse_Idle_Incline_Decline", True, True, False, None),
	"walk_strafe_left": ("HAP_Horse_Walk_Strafe_Left_IP", True, True, False, None),
	"walk_strafe_right": ("HAP_Horse_Walk_Strafe_Right_IP", True, True, False, None),
	"walk_strafe_forward_left": ("HAP_Horse_Walk_Strafe_Forward_Left_IP", True, True, False, None),
	"walk_strafe_forward_right": ("HAP_Horse_Walk_Strafe_Forward_Right_IP", True, True, False, None),
	"trot_strafe_left": ("HAP_Horse_Trot_Strafe_Left_IP", True, True, False, None),
	"trot_strafe_right": ("HAP_Horse_Trot_Strafe_Right_IP", True, True, False, None),
	"trot_strafe_forward_left": ("HAP_Horse_Trot_Strafe_Forward_Left_IP", True, True, False, None),
	"trot_strafe_forward_right": ("HAP_Horse_Trot_Strafe_Forward_Right_IP", True, True, False, None),
	"canter_strafe_left": ("HAP_Horse_Canter_Strafe_Left_IP", True, True, False, None),
	"canter_strafe_right": ("HAP_Horse_Canter_Strafe_Right_IP", True, True, False, None),
	"canter_strafe_forward_left": ("HAP_Horse_Canter_Strafe_Forward_Left_IP", True, True, False, None),
	"canter_strafe_forward_right": ("HAP_Horse_Canter_Strafe_Forward_Right_IP", True, True, False, None),
	"walk_back_left": ("HAP_Horse_Walk_Back_Left_IP", True, True, False, None),
	"walk_back_right": ("HAP_Horse_Walk_Back_Right_IP", True, True, False, None),
	"jump_gallop": ("HAP_Horse_Jump_Gallop", False, True, True, False),
	"jump_sprint": ("HAP_Horse_Jump_Sprint", False, True, True, False),
	"jump_canter_land": ("HAP_Horse_Jump_Canter_Land", False, True, True, False),
	"fall_from_edge": ("HAP_Horse_Fall_From_Edge", False, True, True, False),
	"fall_low": ("HAP_Horse_Fall_Low", True, True, True, None),
	"fall_high": ("HAP_Horse_Fall_High", True, True, True, None),
	"fall_low_forward": ("HAP_Horse_Fall_Low_Forward", True, True, True, None),
	"fall_high_forward": ("HAP_Horse_Fall_High_Forward", True, True, True, None),
	"fall_land": ("HAP_Horse_Fall_Land", False, True, True, False),
	"fall_enter_water": ("HAP_Horse_Fall_Enter_Water", False, True, True, False),
	"swim_idle": ("HAP_Horse_Swim_Idle", True, True, False, None),
	"swim_forward": ("HAP_Horse_Swim_Forward_IP", True, True, False, None),
	"swim_back": ("HAP_Horse_Swim_Back_IP", True, True, False, None),
	"swim_left": ("HAP_Horse_Swim_Left_IP", True, True, False, None),
	"swim_right": ("HAP_Horse_Swim_Right_IP", True, True, False, None),
	"swim_back_left": ("HAP_Horse_Swim_Back_Left_IP", True, True, False, None),
	"swim_back_right": ("HAP_Horse_Swim_Back_Right_IP", True, True, False, None),
	"swim_turn_left_90": ("HAP_Horse_Swim_Turn_Left_90", False, True, False, False),
	"swim_turn_right_90": ("HAP_Horse_Swim_Turn_Right_90", False, True, False, False),
	"sleep": ("HAP_Horse_Sleep", False, True, False, True),
	"eat": ("HAP_Horse_Eat", False, True, False, True),
	"drink": ("HAP_Horse_Drink", False, True, False, True),
	"idle_hop": ("HAP_Horse_Idle_Hop", False, True, False, True),
	"attack_front_legs": ("HAP_Horse_Attack_Front_Legs", False, True, False, False),
	"attack_back_leg": ("HAP_Horse_Attack_Back_Leg", False, True, False, False),
	"attack_back_legs": ("HAP_Horse_Attack_Back_Legs", False, True, False, False),
	"attack_back_leg_right": ("HAP_Horse_Attack_Back_Leg_Right", False, True, False, False),
	"death01_opp": ("HAP_Horse_Death01_Opp", False, True, False, False),
	"death02": ("HAP_Horse_Death02", False, True, False, False),
	"death02_opp": ("HAP_Horse_Death02_Opp", False, True, False, False),
	"death_gallop": ("HAP_Horse_Death_Gallop", False, True, False, False),
	"hit_front_right": ("HAP_Horse_Get_Hit_Front_Right", False, True, False, False),
	"hit_left": ("HAP_Horse_Get_Hit_Left", False, True, False, False),
	"hit_right": ("HAP_Horse_Get_Hit_Right", False, True, False, False),
	"hit_back_left": ("HAP_Horse_Get_Hit_Back_Left", False, True, False, False),
	"hit_back_right": ("HAP_Horse_Get_Hit_Back_Right", False, True, False, False),
}
#the pack kicks with the left hind only, the right is the same clip reflected
#across the horse's midline with the left and right bones swapped
MIRROR_CLIPS = {
	"attack_back_leg_right",
}


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--model", required=True)
	parser.add_argument("--idle-reference", required=True)
	parser.add_argument("--idle", required=True)
	parser.add_argument("--walk", required=True)
	parser.add_argument("--walk-back", required=True)
	parser.add_argument("--walk-left", required=True)
	parser.add_argument("--walk-right", required=True)
	parser.add_argument("--trot", required=True)
	parser.add_argument("--trot-left", required=True)
	parser.add_argument("--trot-right", required=True)
	parser.add_argument("--sprint", required=True)
	parser.add_argument("--sprint-left", required=True)
	parser.add_argument("--sprint-right", required=True)
	parser.add_argument("--jump-forward", required=True)
	parser.add_argument("--jump-canter", required=True)
	parser.add_argument("--canter", required=True)
	parser.add_argument("--canter-left", required=True)
	parser.add_argument("--canter-right", required=True)
	parser.add_argument("--neigh", required=True)
	parser.add_argument("--idle-head-shake", required=True)
	parser.add_argument("--idle-look", required=True)
	parser.add_argument("--idle-look-opp", required=True)
	parser.add_argument("--idle-step", required=True)
	parser.add_argument("--turn-left", required=True)
	parser.add_argument("--turn-right", required=True)
	parser.add_argument("--death", required=True)
	parser.add_argument("--hit", required=True)
	parser.add_argument("--extra", action="append", default=[],
		help="name=path, name from EXTRA_CLIPS")
	parser.add_argument("--texture-root", required=True)
	parser.add_argument("--output-root", required=True)
	return parser.parse_args(values)


def clear_scene():
	if bpy.context.object and bpy.context.object.mode != "OBJECT":
		bpy.ops.object.mode_set(mode="OBJECT")
	for obj in list(bpy.data.objects):
		bpy.data.objects.remove(obj, do_unlink=True)
	for action in list(bpy.data.actions):
		bpy.data.actions.remove(action)


def select_only(objects, active=None):
	bpy.ops.object.select_all(action="DESELECT")
	for obj in objects:
		obj.hide_set(False)
		obj.select_set(True)
	bpy.context.view_layer.objects.active = active or objects[0]


def action_fcurves(action):
	for layer in action.layers:
		for strip in layer.strips:
			for slot in action.slots:
				try:
					bag = strip.channelbag(slot)
				except RuntimeError:
					bag = None
				if bag:
					yield from bag.fcurves


def world_bounds(objects):
	points = [obj.matrix_world @ vertex.co for obj in objects for vertex in obj.data.vertices]
	minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
	maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
	return minimum, maximum


def source_contract(armature, meshes):
	if tuple(sorted(meshes)) != tuple(sorted(MESHES)):
		raise RuntimeError("selected HAP mesh set changed")
	actual = {}
	for name, obj in meshes.items():
		counts = (len(obj.data.vertices), len(obj.data.polygons))
		actual[name] = counts
		if counts != SOURCE_MESH_COUNTS[name]:
			raise RuntimeError(f"{name} changed: {counts}, expected {SOURCE_MESH_COUNTS[name]}")
		unweighted = []
		for vertex in obj.data.vertices:
			if not any(element.weight > 0.0001 for element in vertex.groups):
				unweighted.append(vertex.index)
		if unweighted:
			raise RuntimeError(f"{name} has {len(unweighted)} unweighted vertices")
	missing = set(ANIMATED_BONES) - set(armature.data.bones.keys())
	if missing:
		raise RuntimeError("model is missing animated bones: " + ", ".join(sorted(missing)))
	return actual


def configure_material(name, diffuse_path, normal_path, alpha, roughness, specular):
	material = bpy.data.materials.new(name)
	material.use_nodes = True
	material.use_backface_culling = not alpha
	nodes = material.node_tree.nodes
	nodes.clear()
	output = nodes.new("ShaderNodeOutputMaterial")
	shader = nodes.new("ShaderNodeBsdfPrincipled")
	diffuse = nodes.new("ShaderNodeTexImage")
	normal = nodes.new("ShaderNodeTexImage")
	normal_map = nodes.new("ShaderNodeNormalMap")
	diffuse.name = "Diffuse"
	diffuse.image = bpy.data.images.load(diffuse_path, check_existing=True)
	normal.name = "Normal"
	normal.image = bpy.data.images.load(normal_path, check_existing=True)
	normal.image.colorspace_settings.name = "Non-Color"
	shader.inputs["Roughness"].default_value = roughness
	shader.inputs["Specular IOR Level"].default_value = specular
	links = material.node_tree.links
	links.new(diffuse.outputs["Color"], shader.inputs["Base Color"])
	links.new(normal.outputs["Color"], normal_map.inputs["Color"])
	links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])
	links.new(normal.outputs["Color"], shader.inputs[5])
	if alpha:
		links.new(diffuse.outputs["Alpha"], shader.inputs["Alpha"])
		material.nif_alpha.use_alpha = True
		material.nif_alpha.enable_blending = False
		material.nif_alpha.enable_testing = True
		material.nif_alpha.alpha_test_threshold = 128
	links.new(shader.outputs["BSDF"], output.inputs["Surface"])
	material.nif_shader.bs_shadertype = "BSShaderPPLightingProperty"
	material.nif_shader.specular = True
	material.nif_shader.remappable_textures = True
	material.nif_shader.z_buffer_test = True
	material.nif_shader.z_buffer_write = True
	return material


def prepare_tether_lead():
	source = bpy.data.objects.get("Reins")
	if not source or source.type != "MESH":
		raise RuntimeError("HAP model has no Reins mesh")
	if (len(source.data.vertices), len(source.data.polygons)) != (132, 128):
		raise RuntimeError("HAP Reins topology changed")
	left_names = ("Reins_Bn_Head_L", "Reins_Bn_Neck_L", "Reins_Bn_Hand_L")
	right_names = ("Reins_Bn_Head_R", "Reins_Bn_Neck_R", "Reins_Bn_Hand_R")
	left = {source.vertex_groups[name].index for name in left_names}
	right = {source.vertex_groups[name].index for name in right_names}

	def score(vertex, groups):
		return sum(element.weight for element in vertex.groups
			if element.group in groups)

	def left_vertex(index):
		vertex = source.data.vertices[index]
		return score(vertex, left) > score(vertex, right) + 0.000001

	keep = {polygon.index for polygon in source.data.polygons
		if all(left_vertex(index) for index in polygon.vertices)}
	if len(keep) != 60:
		raise RuntimeError(f"HAP left rein split changed: {len(keep)} faces")
	mesh = bmesh.new()
	mesh.from_mesh(source.data)
	mesh.faces.ensure_lookup_table()
	bmesh.ops.delete(mesh,
		geom=[face for face in mesh.faces if face.index not in keep], context="FACES")
	bmesh.ops.delete(mesh,
		geom=[vertex for vertex in mesh.verts if not vertex.link_faces], context="VERTS")
	mesh.to_mesh(source.data)
	mesh.free()
	source.data.update()
	for name in right_names:
		source.vertex_groups.remove(source.vertex_groups[name])
	counts = (len(source.data.vertices), len(source.data.polygons))
	if counts != SOURCE_MESH_COUNTS["Tether Lead"]:
		raise RuntimeError(f"HAP tether lead split changed: {counts}")
	source.name = "Tether Lead"
	source.data.name = "Tether Lead"
	return source


def prepare_model(args):
	bpy.ops.import_scene.fbx(filepath=args.model, automatic_bone_orientation=False)
	prepare_tether_lead()
	armatures = [obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE"]
	if len(armatures) != 1:
		raise RuntimeError(f"expected one horse armature, found {len(armatures)}")
	armature = armatures[0]
	meshes = {obj.name: obj for obj in bpy.context.scene.objects
		if obj.type == "MESH" and obj.name in MESHES}
	source_counts = source_contract(armature, meshes)
	for obj in list(bpy.context.scene.objects):
		if obj != armature and obj not in meshes.values():
			bpy.data.objects.remove(obj, do_unlink=True)
	for action in list(bpy.data.actions):
		bpy.data.actions.remove(action)
	for name, obj in meshes.items():
		select_only([obj], obj)
		if obj.data.shape_keys:
			obj.shape_key_clear()
		triangulate = obj.modifiers.new("HAPTriangulate", "TRIANGULATE")
		triangulate.quad_method = "BEAUTY"
		triangulate.ngon_method = "BEAUTY"
		bpy.ops.object.modifier_apply(modifier=triangulate.name)
		material_name, diffuse, normal, alpha, roughness, specular = MATERIALS[name]
		material = configure_material(material_name,
			os.path.join(args.texture_root, diffuse), os.path.join(args.texture_root, normal),
			alpha, roughness, specular)
		obj.data.materials.clear()
		obj.data.materials.append(material)
		obj.nif_object.flags = 0x8000E
		obj.nif_object.skeleton_root = armature.name
		body_part = obj.data.attributes.get("BP_TORSO")
		if body_part is None:
			body_part = obj.data.attributes.new("BP_TORSO", "BOOLEAN", "FACE")
		for polygon in body_part.data:
			polygon.value = True
	armature.nif_object.nodetype = "BSFadeNode"
	armature.nif_object.flags = 0x8000E
	armature.nif_object.bsxflags = 16
	add_sockets(armature)
	return armature, meshes, source_counts


def add_sockets(armature):
	select_only([armature], armature)
	bpy.ops.object.mode_set(mode="EDIT")
	world_to_armature = armature.matrix_world.inverted()
	for name, (parent_name, point) in SOCKETS.items():
		bone = armature.data.edit_bones.new(name)
		head = world_to_armature @ Vector(point)
		tail = world_to_armature @ (Vector(point) + Vector((0.0, 0.0, 0.08)))
		bone.head = head
		bone.tail = tail
		bone.parent = armature.data.edit_bones[parent_name]
		bone.use_connect = False
	bpy.ops.object.mode_set(mode="OBJECT")


def normalize_model(armature, meshes):
	transform = Matrix.Rotation(math.radians(90.0), 4, "Z") @ Matrix.Scale(FNV_SCALE, 4)
	mesh_transforms = {obj: transform @ obj.matrix_world for obj in meshes.values()}
	armature_transform = transform @ armature.matrix_world
	for obj, matrix in mesh_transforms.items():
		obj.parent = None
		obj.data.transform(matrix)
		obj.matrix_world = Matrix.Identity(4)
	armature.data.transform(armature_transform)
	armature.matrix_world = Matrix.Identity(4)
	for obj in meshes.values():
		obj.parent = armature
		obj.matrix_parent_inverse = Matrix.Identity(4)
		obj.matrix_basis = Matrix.Identity(4)
		modifier = next((entry for entry in obj.modifiers if entry.type == "ARMATURE"), None)
		if modifier is None:
			raise RuntimeError(f"{obj.name} lost its armature modifier")
		modifier.object = armature
	bpy.context.view_layer.update()


def import_animation(path):
	before = set(bpy.context.scene.objects)
	bpy.ops.import_scene.fbx(filepath=path, automatic_bone_orientation=False)
	objects = list(set(bpy.context.scene.objects) - before)
	nodes = {obj.name: obj for obj in objects if obj.type == "EMPTY"}
	missing = set(ANIMATED_BONES) - set(nodes)
	if missing:
		raise RuntimeError(os.path.basename(path) + " is missing bones: " + ", ".join(sorted(missing)))
	actions = [obj.animation_data.action for obj in nodes.values()
		if obj.animation_data and obj.animation_data.action]
	if not actions:
		raise RuntimeError(os.path.basename(path) + " has no animation actions")
	start = int(round(min(action.frame_range[0] for action in actions)))
	end = int(round(max(action.frame_range[1] for action in actions)))
	return objects, nodes, start, end


def rigid_matrix(matrix):
	return Matrix.LocRotScale(matrix.translation, matrix.to_quaternion().normalized(),
		Vector((1.0, 1.0, 1.0)))


def rotation_difference_degrees(first, second):
	left = tuple(float(value) for value in first)
	right = tuple(float(value) for value in second)
	denominator = math.sqrt(sum(value * value for value in left)
		* sum(value * value for value in right))
	dot = abs(sum(a * b for a, b in zip(left, right))) / denominator
	dot = max(0.0, min(1.0, dot))
	return math.degrees(2.0 * math.acos(dot))


def endpoint_seam(samples):
	raw_rotations = {}
	raw_translations = {}
	for name in ANIMATED_BONES:
		raw_rotations[name] = rotation_difference_degrees(
			samples[0][name].to_quaternion(), samples[-1][name].to_quaternion())
		raw_translations[name] = (samples[0][name].translation
			- samples[-1][name].translation).length
	return {
		"maximum_rotation_degrees": max(raw_rotations.values()),
		"rotation_bone": max(raw_rotations, key=raw_rotations.get),
		"maximum_translation_metres": max(raw_translations.values()),
		"translation_bone": max(raw_translations, key=raw_translations.get),
	}


def close_loop(samples):
	for index, sample in enumerate(samples):
		factor = index / (len(samples) - 1)
		for name in ANIMATED_BONES:
			closure = samples[0][name] @ samples[-1][name].inverted()
			location, rotation, _ = closure.decompose()
			correction = Matrix.LocRotScale(location * factor,
				Quaternion().slerp(rotation, factor), Vector((1.0, 1.0, 1.0)))
			sample[name] = rigid_matrix(correction @ sample[name])


def yaw_delta(first, second):
	first_yaw = first.to_quaternion().to_euler("XYZ").z
	second_yaw = second.to_quaternion().to_euler("XYZ").z
	delta = second_yaw - first_yaw
	return math.atan2(math.sin(delta), math.cos(delta))


def mirror_bone_name(name):
	if name.startswith("L "):
		return "R " + name[2:]
	if name.startswith("R "):
		return "L " + name[2:]
	if name == "Ear L":
		return "Ear R"
	if name == "Ear R":
		return "Ear L"
	return name


def mirror_samples(samples, reference):
	#the source horse walks along -y, so its midline is the yz plane. reflecting a
	#bone's frame twists its axes, so what is reflected is each bone's offset from
	#the rest pose, then laid onto the opposite bone's own rest frame
	reflect = Matrix.Diagonal((-1.0, 1.0, 1.0, 1.0))
	mirrored = []
	for sample in samples:
		frame = {}
		for name, matrix in sample.items():
			delta = matrix @ reference[name].inverted()
			target = mirror_bone_name(name)
			frame[target] = rigid_matrix(reflect @ delta @ reflect @ reference[target])
		mirrored.append(frame)
	return mirrored


def remove_planar_root(samples, reference):
	reference_root = reference["CG"]
	reference_planar = Vector((reference_root.translation.x,
		reference_root.translation.y, 0.0))
	for sample in samples:
		root = sample["CG"]
		root_planar = Vector((root.translation.x, root.translation.y, 0.0))
		rotation = Matrix.Rotation(-yaw_delta(reference_root, root), 4, "Z")
		translation = reference_planar - rotation.to_3x3() @ root_planar
		correction = Matrix.Translation(translation) @ rotation
		for name in ANIMATED_BONES:
			sample[name] = rigid_matrix(correction @ sample[name])


def remove_vertical_root(samples, reference):
	reference_height = reference["CG"].translation.z
	for sample in samples:
		height = sample["CG"].translation.z
		correction = Matrix.Translation((0.0, 0.0, reference_height - height))
		for name in ANIMATED_BONES:
			sample[name] = rigid_matrix(correction @ sample[name])


def reference_pose(path):
	objects, nodes, start, _ = import_animation(path)
	bpy.context.scene.frame_set(start)
	bpy.context.view_layer.update()
	result = {name: rigid_matrix(nodes[name].matrix_world.copy()) for name in ANIMATED_BONES}
	remove_animation_objects(objects)
	return result


def remove_animation_objects(objects):
	for obj in objects:
		bpy.data.objects.remove(obj, do_unlink=True)
	for action in list(bpy.data.actions):
		if action.users == 0 and "|Take " in action.name:
			bpy.data.actions.remove(action)


def bone_depth(bone):
	depth = 0
	while bone.parent:
		depth += 1
		bone = bone.parent
	return depth


def bake_clip(armature, source_path, reference, sequence_name, loop=True,
		remove_root_planar=False, remove_root_vertical=False, close_endpoints=None,
		mirror=False):
	if close_endpoints is None:
		close_endpoints = loop
	objects, nodes, start, end = import_animation(source_path)
	samples = []
	for source_frame in range(start, end + 1):
		bpy.context.scene.frame_set(source_frame)
		bpy.context.view_layer.update()
		samples.append({name: rigid_matrix(nodes[name].matrix_world.copy())
			for name in ANIMATED_BONES})
	remove_animation_objects(objects)
	if mirror:
		samples = mirror_samples(samples, reference)
	seconds = (len(samples) - 1) / 30.0
	source_root_delta = samples[-1]["CG"].translation - samples[0]["CG"].translation
	source_root_heights = [(sample["CG"].translation.z - samples[0]["CG"].translation.z)
		* FNV_SCALE for sample in samples]
	source_root_yaw = math.degrees(yaw_delta(samples[0]["CG"], samples[-1]["CG"]))
	source_to_fnv = Matrix.Rotation(math.radians(90.0), 4, "Z") @ Matrix.Scale(FNV_SCALE, 4)
	base_root_delta = source_to_fnv.to_3x3() @ source_root_delta
	root_motion = {
		"source_delta_metres": list(source_root_delta),
		"source_yaw_delta_degrees": source_root_yaw,
		"base_delta_units": list(base_root_delta),
		"creature_forward_axis": "+Y",
		"creature_forward_distance_units": base_root_delta.x,
		"creature_forward_speed_units_per_second": base_root_delta.x / seconds,
		"source_root_height_units": source_root_heights,
	}
	if remove_root_planar:
		remove_planar_root(samples, reference)
	if remove_root_vertical:
		remove_vertical_root(samples, reference)
	raw_seam = endpoint_seam(samples)
	if close_endpoints:
		#unity imports these clips with loop blend; spread its endpoint correction over the cycle
		close_loop(samples)
	cycle_type = "CYCLE_LOOP" if loop else "CYCLE_CLAMP"
	old = bpy.data.actions.get(sequence_name)
	if old:
		bpy.data.actions.remove(old)
	action = bpy.data.actions.new(sequence_name)
	action.use_frame_range = True
	action.frame_start = 0
	action.frame_end = end - start
	action["nifanimation.sequence_name"] = sequence_name
	action["nifanimation.cycle_type"] = cycle_type
	action.nifanimation.cycle_type = cycle_type
	armature.animation_data_create()
	armature.animation_data.action = action
	armature.data.pose_position = "POSE"
	scene = bpy.context.scene
	scene.frame_start = 0
	scene.frame_end = end - start
	scene.render.fps = 30
	target_rest = {
		name: armature.matrix_world @ armature.data.bones[name].matrix_local
		for name in ANIMATED_BONES
	}
	ordered = sorted(ANIMATED_BONES, key=lambda name: bone_depth(armature.data.bones[name]))
	root_positions = []
	first_rotations = {}
	first_locations = {}
	last_rotations = {}
	previous_rotations = {}
	max_adjacent_angle = 0.0
	max_adjacent_bone = None
	fnv_to_source = source_to_fnv.inverted()
	for output_frame, source_frame in enumerate(samples):
		pose_matrices = {}
		for name in ordered:
			delta = source_to_fnv @ (source_frame[name] @ reference[name].inverted()) @ fnv_to_source
			desired_world = delta @ target_rest[name]
			if name == "CG":
				desired_world.translation.x = target_rest[name].translation.x
				desired_world.translation.y = target_rest[name].translation.y
				if remove_root_vertical:
					desired_world.translation.z = target_rest[name].translation.z
			pose_bone = armature.pose.bones[name]
			bone = pose_bone.bone
			desired_pose = armature.matrix_world.inverted() @ desired_world
			arguments = {}
			if pose_bone.parent:
				arguments = {
					"parent_matrix": pose_matrices[pose_bone.parent.name],
					"parent_matrix_local": pose_bone.parent.bone.matrix_local,
				}
			basis = bone.convert_local_to_pose(desired_pose, bone.matrix_local,
				invert=True, **arguments)
			location, quaternion, _ = basis.decompose()
			if name != "CG":
				location = Vector((0.0, 0.0, 0.0))
			quaternion.normalize()
			if close_endpoints and output_frame == len(samples) - 1:
				location = first_locations[name].copy()
				quaternion = first_rotations[name].copy()
			if name in previous_rotations and quaternion.dot(previous_rotations[name]) < 0:
				quaternion.negate()
			basis = Matrix.LocRotScale(location, quaternion, Vector((1.0, 1.0, 1.0)))
			pose_matrices[name] = bone.convert_local_to_pose(basis, bone.matrix_local,
				**arguments)
			pose_bone.rotation_mode = "QUATERNION"
			pose_bone.location = location
			pose_bone.rotation_quaternion = quaternion
			pose_bone.scale = Vector((1.0, 1.0, 1.0))
			if name in previous_rotations:
				angle = rotation_difference_degrees(previous_rotations[name], quaternion)
				if angle > max_adjacent_angle:
					max_adjacent_angle = angle
					max_adjacent_bone = name
			previous_rotations[name] = quaternion
			pose_bone.keyframe_insert("rotation_quaternion", frame=output_frame, group=name)
			if name == "CG":
				pose_bone.keyframe_insert("location", frame=output_frame, group=name)
				root_positions.append(tuple(pose_bone.location))
			if output_frame == 0:
				first_locations[name] = location.copy()
				first_rotations[name] = quaternion.copy()
			if output_frame == len(samples) - 1:
				last_rotations[name] = quaternion.copy()
	for curve in action_fcurves(action):
		for key in curve.keyframe_points:
			key.interpolation = "LINEAR"
	loop_angles = {name: rotation_difference_degrees(first_rotations[name],
		last_rotations[name]) for name in ANIMATED_BONES}
	root_min = [min(point[axis] for point in root_positions) for axis in range(3)]
	root_max = [max(point[axis] for point in root_positions) for axis in range(3)]
	return action, {
		"source": os.path.basename(source_path),
		"frames": len(samples),
		"fps": 30,
		"seconds": seconds,
		"source_frame_range": [start, end],
		"controls": len(ANIMATED_BONES),
		"cycle_type": cycle_type,
		"endpoints_closed": close_endpoints,
		"source_planar_root_removed": remove_root_planar,
		"source_vertical_root_removed": remove_root_vertical,
		"root_motion": root_motion,
		"raw_endpoint_seam": raw_seam,
		"root_location_range": [root_min, root_max],
		"maximum_endpoint_rotation_degrees": max(loop_angles.values()),
		"endpoint_rotation_bone": max(loop_angles, key=loop_angles.get),
		"maximum_adjacent_rotation_degrees": max_adjacent_angle,
		"adjacent_rotation_bone": max_adjacent_bone,
	}


def create_box(name, dimensions, centre):
	half = Vector(dimensions) * 0.5
	vertices = [(x, y, z) for x in (-half.x, half.x) for y in (-half.y, half.y)
		for z in (-half.z, half.z)]
	faces = [
		(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1),
		(2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3),
	]
	mesh = bpy.data.meshes.new(name + "_Mesh")
	mesh.from_pydata(vertices, [], faces)
	mesh.update()
	obj = bpy.data.objects.new(name, mesh)
	bpy.context.scene.collection.objects.link(obj)
	obj.location = centre
	return obj


def add_bound(armature, minimum, maximum):
	dimensions = maximum - minimum
	centre = (minimum + maximum) * 0.5
	bound = create_box("HorseBound", dimensions, centre)
	select_only([bound], bound)
	bpy.ops.rigidbody.object_add()
	bound.rigid_body.type = "ACTIVE"
	bound.rigid_body.collision_shape = "BOX"
	bound.rigid_body.kinematic = True
	bound.rigid_body.mass = 450.0
	bound.hide_render = True
	world_matrix = bound.matrix_world.copy()
	bound.parent = armature
	bound.matrix_parent_inverse = armature.matrix_world.inverted()
	bound.matrix_world = world_matrix
	return bound


def export_nif(filepath, objects):
	os.makedirs(os.path.dirname(filepath), exist_ok=True)
	select_only(objects, objects[0])
	result = bpy.ops.export_scene.nif(
		filepath=filepath,
		animation="GEOM_NIF",
		stripify=False,
		scale_correction=NIF_SCALE_CORRECTION,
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
	patched = 0
	for block in blocks:
		if not isinstance(block, NifClasses.BSShaderTextureSet) or not block.textures:
			continue
		diffuse = str(block.textures[0]).lower()
		paths = next((values for suffix, values in TEXTURE_PATCHES.items()
			if diffuse.endswith(suffix)), None)
		if paths:
			block.textures[0] = paths[0]
			block.textures[1] = paths[1]
			patched += 1
	for block in blocks:
		if isinstance(block, NifClasses.NiAVObject) and block.name == "Tether Lead":
			block.flags |= 1
	if patched != len(MESHES):
		raise RuntimeError(f"patched {patched} horse texture sets, expected {len(MESHES)}")
	affected_bones = set(affected_bones)
	for skeleton_root in skeleton_roots:
		children = [child for child in skeleton_root.children
			if not isinstance(child, NifClasses.NiNode) or child in affected_bones]
		skeleton_root.num_children = len(children)
		skeleton_root.reset_field("children")
		for index, child in enumerate(children):
			skeleton_root.children[index] = child
	if data.roots:
		data.roots[0].name = "Scene Root"
	data.validate()
	with open(filepath, "wb") as stream:
		data.write(stream)


def export_kf(armature, action, filepath, report):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses
	armature.data.pose_position = "POSE"
	armature.animation_data.action = action
	bpy.context.scene.frame_start = 0
	bpy.context.scene.frame_end = report["frames"] - 1
	select_only([armature], armature)
	result = bpy.ops.export_scene.kf(filepath=filepath, use_selected=True,
		scale_correction=NIF_SCALE_CORRECTION)
	if "FINISHED" not in result:
		raise RuntimeError(f"KF export failed for {filepath}: {result}")
	with open(filepath, "rb") as stream:
		data = NifFormat.NifFile.from_stream(stream)
	if len(data.roots) != 1 or not isinstance(data.roots[0], NifClasses.NiControllerSequence):
		raise RuntimeError("KF export did not produce one controller sequence")
	sequence = data.roots[0]
	data.version = 0x14020007
	data.user_version = 11
	data.user_version_2 = 34
	sequence.name = action.name
	sequence.cycle_type = (NifClasses.CycleType.CYCLE_LOOP
		if report["cycle_type"] == "CYCLE_LOOP" else NifClasses.CycleType.CYCLE_CLAMP)
	sequence.frequency = 1.0
	sequence.start_time = 0.0
	sequence.stop_time = report["seconds"]
	keys = NifClasses.NiTextKeyExtraData(data.context)
	keys.num_text_keys = 2
	keys.reset_field("text_keys")
	keys.text_keys[0].time = 0.0
	keys.text_keys[0].value = "start"
	keys.text_keys[1].time = report["seconds"]
	keys.text_keys[1].value = "end"
	sequence.text_keys = keys
	for block in sequence.controlled_blocks:
		block.priority = 50
	data.validate()
	with open(filepath, "wb") as stream:
		data.write(stream)


def look_at(obj, target):
	obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()


def configure_preview():
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 1000
	scene.render.resolution_y = 800
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.world = bpy.data.worlds.new("HorsePreviewWorld")
	scene.world.use_nodes = True
	scene.world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.025, 0.028, 0.035, 1)
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.65
	bpy.ops.mesh.primitive_plane_add(size=700, location=(0, 0, -0.4))
	ground = bpy.context.object
	ground.name = "PreviewGround"
	material = bpy.data.materials.new("PreviewGroundMaterial")
	material.diffuse_color = (0.08, 0.09, 0.07, 1)
	ground.data.materials.append(material)
	bpy.ops.object.light_add(type="SUN", location=(175, -210, 294))
	key = bpy.context.object
	key.data.energy = 3.2
	key.data.angle = math.radians(12.0)
	look_at(key, (0, 0, 72))
	bpy.ops.object.light_add(type="AREA", location=(-210, 70, 196))
	fill = bpy.context.object
	fill.data.energy = 240000
	fill.data.size = 280
	look_at(fill, (0, 0, 72))
	bpy.ops.object.camera_add(location=(252, -336, 185.5))
	camera = bpy.context.object
	camera.data.lens = 58
	camera.data.clip_end = 2000
	look_at(camera, (0, 0, 71.4))
	scene.camera = camera
	return ground, key, fill, camera


def render_previews(armature, clips, output_root):
	preview_objects = configure_preview()
	for label, (action, report) in clips.items():
		armature.animation_data.action = action
		armature.data.pose_position = "POSE"
		frames = [(label, (report["frames"] - 1) // 2)]
		if label == "walk":
			frames.extend((("walk_start", 0), ("walk_end", report["frames"] - 1)))
		for preview_name, frame in frames:
			bpy.context.scene.frame_set(frame)
			bpy.context.view_layer.update()
			bpy.context.scene.render.filepath = os.path.join(
				output_root, f"preview_{preview_name}.png")
			bpy.ops.render.render(write_still=True)
	for obj in preview_objects:
		bpy.data.objects.remove(obj, do_unlink=True)


def main():
	args = parse_args()
	os.makedirs(args.output_root, exist_ok=True)
	clear_scene()
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = NIF_SCALE_CORRECTION
	armature, meshes, source_counts = prepare_model(args)
	source_minimum, source_maximum = world_bounds(list(meshes.values()))
	normalize_model(armature, meshes)
	armature.name = "Scene Root"
	for obj in meshes.values():
		obj.nif_object.skeleton_root = armature.name
	minimum, maximum = world_bounds(list(meshes.values()))
	reference = reference_pose(args.idle_reference)
	idle_action, idle_report = bake_clip(armature, args.idle, reference, "HAP_Horse_Idle")
	walk_action, walk_report = bake_clip(armature, args.walk, reference, "HAP_Horse_Walk_IP")
	walk_back_action, walk_back_report = bake_clip(armature, args.walk_back, reference,
		"HAP_Horse_Walk_Back_IP")
	walk_left_action, walk_left_report = bake_clip(armature, args.walk_left, reference,
		"HAP_Horse_Walk_Left_IP", remove_root_planar=True)
	walk_right_action, walk_right_report = bake_clip(armature, args.walk_right, reference,
		"HAP_Horse_Walk_Right_IP", remove_root_planar=True)
	trot_action, trot_report = bake_clip(armature, args.trot, reference, "HAP_Horse_Trot_IP")
	trot_left_action, trot_left_report = bake_clip(armature, args.trot_left, reference,
		"HAP_Horse_Trot_Left_IP", remove_root_planar=True)
	trot_right_action, trot_right_report = bake_clip(armature, args.trot_right, reference,
		"HAP_Horse_Trot_Right_IP", remove_root_planar=True)
	sprint_action, sprint_report = bake_clip(armature, args.sprint, reference,
		"HAP_Horse_Sprint_IP", remove_root_planar=True)
	sprint_left_action, sprint_left_report = bake_clip(armature, args.sprint_left,
		reference, "HAP_Horse_Sprint_Left_IP", remove_root_planar=True)
	sprint_right_action, sprint_right_report = bake_clip(armature, args.sprint_right,
		reference, "HAP_Horse_Sprint_Right_IP", remove_root_planar=True)
	jump_forward_action, jump_forward_report = bake_clip(armature, args.jump_forward,
		reference, "HAP_Horse_Jump_Forward", loop=False, remove_root_planar=True,
		remove_root_vertical=True)
	jump_canter_action, jump_canter_report = bake_clip(armature, args.jump_canter,
		reference, "HAP_Horse_Jump_Canter", loop=False, remove_root_planar=True,
		remove_root_vertical=True)
	canter_action, canter_report = bake_clip(armature, args.canter, reference,
		"HAP_Horse_Canter_IP", remove_root_planar=True)
	canter_left_action, canter_left_report = bake_clip(armature, args.canter_left,
		reference, "HAP_Horse_Canter_Left_IP", remove_root_planar=True)
	canter_right_action, canter_right_report = bake_clip(armature, args.canter_right,
		reference, "HAP_Horse_Canter_Right_IP", remove_root_planar=True)
	neigh_action, neigh_report = bake_clip(armature, args.neigh, reference,
		"HAP_Horse_Neigh", loop=False, remove_root_planar=True)
	idle_head_shake_action, idle_head_shake_report = bake_clip(armature,
		args.idle_head_shake, reference, "HAP_Horse_Idle_Head_Shake", loop=False,
		remove_root_planar=True, close_endpoints=True)
	idle_look_action, idle_look_report = bake_clip(armature, args.idle_look,
		reference, "HAP_Horse_Idle_Look", loop=False, remove_root_planar=True,
		close_endpoints=True)
	idle_look_opp_action, idle_look_opp_report = bake_clip(armature,
		args.idle_look_opp, reference, "HAP_Horse_Idle_Look_Opp", loop=False,
		remove_root_planar=True, close_endpoints=True)
	idle_step_action, idle_step_report = bake_clip(armature, args.idle_step,
		reference, "HAP_Horse_Idle_Step", loop=False, remove_root_planar=True,
		close_endpoints=True)
	turn_left_action, turn_left_report = bake_clip(armature, args.turn_left, reference,
		"HAP_Horse_Turn_Left_IP", remove_root_planar=True)
	turn_right_action, turn_right_report = bake_clip(armature, args.turn_right, reference,
		"HAP_Horse_Turn_Right_IP", remove_root_planar=True)
	death_action, death_report = bake_clip(armature, args.death, reference,
		"HAP_Horse_Death01", loop=False, remove_root_planar=True)
	hit_action, hit_report = bake_clip(armature, args.hit, reference,
		"HAP_Horse_Get_Hit_Front_Left", loop=False)
	extra = {}
	for entry in args.extra:
		name, path = entry.split("=", 1)
		sequence, loop, planar, vertical, close = EXTRA_CLIPS[name]
		extra[name] = bake_clip(armature, path, reference, sequence, loop=loop,
			remove_root_planar=planar, remove_root_vertical=vertical,
			close_endpoints=close, mirror=name in MIRROR_CLIPS)
	clips = {
		"idle": (idle_action, idle_report),
		"walk": (walk_action, walk_report),
		"walk_back": (walk_back_action, walk_back_report),
		"walk_left": (walk_left_action, walk_left_report),
		"walk_right": (walk_right_action, walk_right_report),
		"trot": (trot_action, trot_report),
		"trot_left": (trot_left_action, trot_left_report),
		"trot_right": (trot_right_action, trot_right_report),
		"sprint": (sprint_action, sprint_report),
		"sprint_left": (sprint_left_action, sprint_left_report),
		"sprint_right": (sprint_right_action, sprint_right_report),
		"jump_forward": (jump_forward_action, jump_forward_report),
		"jump_canter": (jump_canter_action, jump_canter_report),
		"canter": (canter_action, canter_report),
		"canter_left": (canter_left_action, canter_left_report),
		"canter_right": (canter_right_action, canter_right_report),
		"neigh": (neigh_action, neigh_report),
		"idle_head_shake": (idle_head_shake_action, idle_head_shake_report),
		"idle_look": (idle_look_action, idle_look_report),
		"idle_look_opp": (idle_look_opp_action, idle_look_opp_report),
		"idle_step": (idle_step_action, idle_step_report),
		"turn_left": (turn_left_action, turn_left_report),
		"turn_right": (turn_right_action, turn_right_report),
		"death": (death_action, death_report),
		"hit": (hit_action, hit_report),
	}
	clips.update(extra)
	render_previews(armature, clips, args.output_root)
	blend = os.path.join(args.output_root, "hap_horse.blend")
	bpy.ops.wm.save_as_mainfile(filepath=blend)
	skeleton = os.path.join(args.output_root, "skeleton.nif")
	body = os.path.join(args.output_root, "horse.nif")
	idle_kf = os.path.join(args.output_root, "HAP_Horse_Idle.kf")
	walk_kf = os.path.join(args.output_root, "HAP_Horse_Walk_IP.kf")
	walk_back_kf = os.path.join(args.output_root, "HAP_Horse_Walk_Back_IP.kf")
	walk_left_kf = os.path.join(args.output_root, "HAP_Horse_Walk_Left_IP.kf")
	walk_right_kf = os.path.join(args.output_root, "HAP_Horse_Walk_Right_IP.kf")
	trot_kf = os.path.join(args.output_root, "HAP_Horse_Trot_IP.kf")
	trot_left_kf = os.path.join(args.output_root, "HAP_Horse_Trot_Left_IP.kf")
	trot_right_kf = os.path.join(args.output_root, "HAP_Horse_Trot_Right_IP.kf")
	sprint_kf = os.path.join(args.output_root, "HAP_Horse_Sprint_IP.kf")
	sprint_left_kf = os.path.join(args.output_root, "HAP_Horse_Sprint_Left_IP.kf")
	sprint_right_kf = os.path.join(args.output_root, "HAP_Horse_Sprint_Right_IP.kf")
	jump_forward_kf = os.path.join(args.output_root, "HAP_Horse_Jump_Forward.kf")
	neigh_kf = os.path.join(args.output_root, "HAP_Horse_Neigh.kf")
	idle_head_shake_kf = os.path.join(args.output_root,
		"HAP_Horse_Idle_Head_Shake.kf")
	idle_look_kf = os.path.join(args.output_root, "HAP_Horse_Idle_Look.kf")
	idle_look_opp_kf = os.path.join(args.output_root,
		"HAP_Horse_Idle_Look_Opp.kf")
	idle_step_kf = os.path.join(args.output_root, "HAP_Horse_Idle_Step.kf")
	jump_canter_kf = os.path.join(args.output_root, "HAP_Horse_Jump_Canter.kf")
	canter_kf = os.path.join(args.output_root, "HAP_Horse_Canter_IP.kf")
	canter_left_kf = os.path.join(args.output_root, "HAP_Horse_Canter_Left_IP.kf")
	canter_right_kf = os.path.join(args.output_root, "HAP_Horse_Canter_Right_IP.kf")
	turn_left_kf = os.path.join(args.output_root, "HAP_Horse_Turn_Left_IP.kf")
	turn_right_kf = os.path.join(args.output_root, "HAP_Horse_Turn_Right_IP.kf")
	death_kf = os.path.join(args.output_root, "HAP_Horse_Death01.kf")
	hit_kf = os.path.join(args.output_root, "HAP_Horse_Get_Hit_Front_Left.kf")
	bound = add_bound(armature, minimum, maximum)
	armature.animation_data.action = None
	armature.data.pose_position = "REST"
	export_nif(skeleton, [armature, bound])
	bpy.data.objects.remove(bound, do_unlink=True)
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	export_nif(body, [armature, *meshes.values()])
	patch_body(body)
	export_kf(armature, idle_action, idle_kf, idle_report)
	export_kf(armature, walk_action, walk_kf, walk_report)
	export_kf(armature, walk_back_action, walk_back_kf, walk_back_report)
	export_kf(armature, walk_left_action, walk_left_kf, walk_left_report)
	export_kf(armature, walk_right_action, walk_right_kf, walk_right_report)
	export_kf(armature, trot_action, trot_kf, trot_report)
	export_kf(armature, trot_left_action, trot_left_kf, trot_left_report)
	export_kf(armature, trot_right_action, trot_right_kf, trot_right_report)
	export_kf(armature, sprint_action, sprint_kf, sprint_report)
	export_kf(armature, sprint_left_action, sprint_left_kf, sprint_left_report)
	export_kf(armature, sprint_right_action, sprint_right_kf, sprint_right_report)
	export_kf(armature, jump_forward_action, jump_forward_kf, jump_forward_report)
	export_kf(armature, neigh_action, neigh_kf, neigh_report)
	export_kf(armature, idle_head_shake_action, idle_head_shake_kf,
		idle_head_shake_report)
	export_kf(armature, idle_look_action, idle_look_kf, idle_look_report)
	export_kf(armature, idle_look_opp_action, idle_look_opp_kf,
		idle_look_opp_report)
	export_kf(armature, idle_step_action, idle_step_kf, idle_step_report)
	export_kf(armature, jump_canter_action, jump_canter_kf, jump_canter_report)
	export_kf(armature, canter_action, canter_kf, canter_report)
	export_kf(armature, canter_left_action, canter_left_kf, canter_left_report)
	export_kf(armature, canter_right_action, canter_right_kf, canter_right_report)
	export_kf(armature, turn_left_action, turn_left_kf, turn_left_report)
	export_kf(armature, turn_right_action, turn_right_kf, turn_right_report)
	export_kf(armature, death_action, death_kf, death_report)
	export_kf(armature, hit_action, hit_kf, hit_report)
	extra_kf = {}
	for name, (action, clip_report) in extra.items():
		extra_kf[name] = os.path.join(args.output_root, EXTRA_CLIPS[name][0] + ".kf")
		export_kf(armature, action, extra_kf[name], clip_report)
	triangle_counts = {}
	for name, obj in meshes.items():
		obj.data.calc_loop_triangles()
		triangle_counts[name] = len(obj.data.loop_triangles)
	report = {
		"schema": "drivables-hap-horse-spike-v1",
		"model": os.path.basename(args.model),
		"scale_units_per_metre": FNV_SCALE,
		"source_mesh_counts": {name: list(values) for name, values in source_counts.items()},
		"triangles": triangle_counts,
		"source_bounds_metres": {"minimum": list(source_minimum), "maximum": list(source_maximum),
			"dimensions": list(source_maximum - source_minimum)},
		"orientation": "source -Y forward rotated to FNV +X forward",
		"fnv_bounds": {"minimum": list(minimum), "maximum": list(maximum),
			"dimensions": list(maximum - minimum)},
		"animated_bones": list(ANIMATED_BONES),
		"unity_mount_datum": {name: list(values) for name, values in UNITY_MOUNT_DATUM.items()},
		"sockets": {name: {"parent": parent, "source_blender_metres": list(point),
			"world_fnv": [-point[1] * FNV_SCALE, point[0] * FNV_SCALE,
				point[2] * FNV_SCALE]}
			for name, (parent, point) in SOCKETS.items()},
		"clips": {
			"idle": idle_report,
			"walk": walk_report,
			"walk_back": walk_back_report,
			"walk_left": walk_left_report,
			"walk_right": walk_right_report,
			"trot": trot_report,
			"trot_left": trot_left_report,
			"trot_right": trot_right_report,
			"sprint": sprint_report,
			"sprint_left": sprint_left_report,
			"sprint_right": sprint_right_report,
			"jump_forward": jump_forward_report,
			"jump_canter": jump_canter_report,
			"canter": canter_report,
			"canter_left": canter_left_report,
			"canter_right": canter_right_report,
			"neigh": neigh_report,
			"idle_head_shake": idle_head_shake_report,
			"idle_look": idle_look_report,
			"idle_look_opp": idle_look_opp_report,
			"idle_step": idle_step_report,
			"turn_left": turn_left_report,
			"turn_right": turn_right_report,
			"death": death_report,
			"hit": hit_report,
		},
		"outputs": {
			"blend": blend, "skeleton": skeleton, "body": body,
			"idle_kf": idle_kf, "walk_kf": walk_kf, "trot_kf": trot_kf,
			"walk_back_kf": walk_back_kf,
			"walk_left_kf": walk_left_kf, "walk_right_kf": walk_right_kf,
			"trot_left_kf": trot_left_kf, "trot_right_kf": trot_right_kf,
			"sprint_kf": sprint_kf, "sprint_left_kf": sprint_left_kf,
			"sprint_right_kf": sprint_right_kf, "jump_forward_kf": jump_forward_kf,
			"neigh_kf": neigh_kf, "jump_canter_kf": jump_canter_kf,
			"idle_head_shake_kf": idle_head_shake_kf,
			"idle_look_kf": idle_look_kf,
			"idle_look_opp_kf": idle_look_opp_kf,
			"idle_step_kf": idle_step_kf,
			"canter_kf": canter_kf, "canter_left_kf": canter_left_kf,
			"canter_right_kf": canter_right_kf,
			"turn_left_kf": turn_left_kf, "turn_right_kf": turn_right_kf,
			"death_kf": death_kf, "hit_kf": hit_kf,
		},
	}
	for name, (_, clip_report) in extra.items():
		report["clips"][name] = clip_report
		report["outputs"][name + "_kf"] = extra_kf[name]
	with open(os.path.join(args.output_root, "build_report.json"), "w",
			encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
