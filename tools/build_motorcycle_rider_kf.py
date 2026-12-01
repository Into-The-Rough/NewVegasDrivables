import argparse
import json
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector


SEQUENCE = "SpecialIdle_DrvMotorcycleRider"
TEMPLATE_ACTION = "J3xSitTemplate"
#vehicle-space points in blender units (game units / 10), measured from the
#niftools-evaluated skinned mesh, which matches the game-calibrated wheel
#radius (23.5) where raw pyffi skin math does not (FrontAdjust scale 0.88)
#actor forward is -x and left is -y in blender import space, the motorcycle
#scene frame uses the same axes, so body space maps to vehicle space 1:1
PELVIS_VEHICLE = Vector((1.1, 0.0, 7.42))
GRIPS = {"L": Vector((-4.59, -2.88, 7.42)), "R": Vector((-4.59, 2.88, 7.42))}
WRISTS = {"L": Vector((-3.85, -2.80, 9.38)), "R": Vector((-3.85, 2.80, 9.38))}
#feet rest on the exhaust flank step, the slatted tray further back is too low
#for a seated leg (a 51 unit drop reads as standing)
ANKLES = {"L": Vector((-0.90, -1.75, 3.87)), "R": Vector((-0.90, 1.75, 3.87))}
BOARDS = {"L": Vector((-0.90, -1.70, 3.16)), "R": Vector((-0.90, 1.70, 3.16))}
#keep a mild forward lean; the runtime limb solver follows the steering grips
SPINE_LEAN = (("Bip01 Spine", 2.0), ("Bip01 Spine1", 1.0), ("Bip01 Spine2", 1.0))
NECK_COUNTER = (("Bip01 Neck", 1.0), ("Bip01 Neck1", 1.0), ("Bip01 Head", 4.0))
ARM_BONES = {
	"L": ("Bip01 UpperArm.L", "Bip01 Forearm.L", "Bip01 Hand.L"),
	"R": ("Bip01 UpperArm.R", "Bip01 Forearm.R", "Bip01 Hand.R"),
}
LEG_BONES = {
	"L": ("Bip01 Thigh.L", "Bip01 Calf.L", "Bip01 Foot.L", "Bip01 Toe0.L"),
	"R": ("Bip01 Thigh.R", "Bip01 Calf.R", "Bip01 Foot.R", "Bip01 Toe0.R"),
}
HIDDEN_VEHICLE_SHAPES = (
	"CarBody1",
	"70_steering_wheel_plastic_",
	"70_steering_wheel_metal_",
	"70_steering_wheel_bump_stitching_",
	"70_steering_wheel_bump_leather2_",
)


def parse_args():
	arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--template")
	parser.add_argument("--motorcycle", required=True)
	parser.add_argument("--output")
	parser.add_argument("--blend")
	parser.add_argument("--preview-dir", required=True)
	parser.add_argument("--preview-prefix", default="solve")
	parser.add_argument("--report")
	parser.add_argument("--final-kf")
	return parser.parse_args(arguments)


def clear_scene():
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	for action in list(bpy.data.actions):
		bpy.data.actions.remove(action)


def select_only(obj):
	bpy.ops.object.select_all(action="DESELECT")
	obj.hide_set(False)
	obj.select_set(True)
	bpy.context.view_layer.objects.active = obj


def import_player(skeleton, animation, action_name):
	bpy.ops.import_scene.nif(filepath=skeleton)
	armatures = [obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE"]
	if len(armatures) != 1 or len(armatures[0].data.bones) != 65:
		raise RuntimeError("vanilla player skeleton did not import as one 65-bone armature")
	armature = armatures[0]
	for obj in list(bpy.context.scene.objects):
		if obj != armature:
			bpy.data.objects.remove(obj, do_unlink=True)
	select_only(armature)
	bpy.ops.import_scene.kf(
		filepath=animation,
		files=[{"name": os.path.basename(animation)}],
	)
	if not armature.animation_data or not armature.animation_data.action:
		raise RuntimeError("animation did not bind to the player skeleton")
	if armature.animation_data.action.name != action_name:
		raise RuntimeError(f"unexpected action {armature.animation_data.action.name}")
	armature.name = "MotorcycleRider"
	bpy.context.scene.frame_set(0)
	bpy.context.view_layer.update()
	return armature


def set_global_rotation(pose_bone, rotation):
	matrix = rotation.to_4x4()
	matrix.translation = pose_bone.head.copy()
	pose_bone.matrix = matrix


def rotate_global(pose_bone, degrees, axis):
	delta = Matrix.Rotation(math.radians(degrees), 4, axis)
	set_global_rotation(pose_bone, delta.to_3x3() @ pose_bone.matrix.to_3x3())
	bpy.context.view_layer.update()


def aim_bone(pose_bone, child_position, target_position):
	origin = pose_bone.head.copy()
	current = child_position - origin
	desired = target_position - origin
	if current.length < 0.0001 or desired.length < 0.0001:
		raise RuntimeError(f"cannot aim {pose_bone.name}")
	delta = current.rotation_difference(desired)
	set_global_rotation(pose_bone, delta.to_matrix() @ pose_bone.matrix.to_3x3())
	bpy.context.view_layer.update()


def solve_chain(armature, root_name, middle_name, end_name, target, pole_hint):
	root = armature.pose.bones[root_name]
	middle = armature.pose.bones[middle_name]
	end = armature.pose.bones[end_name]
	start = root.head.copy()
	upper_length = (middle.head - start).length
	lower_length = (end.head - middle.head).length
	direction = target - start
	distance = direction.length
	if min(upper_length, lower_length, distance) < 0.001:
		raise RuntimeError(f"cannot solve {root_name}")
	direction.normalize()
	distance = min(distance, upper_length + lower_length - 0.001)
	distance = max(distance, abs(upper_length - lower_length) + 0.001)
	along = (
		upper_length * upper_length - lower_length * lower_length + distance * distance
	) / (2.0 * distance)
	height = math.sqrt(max(0.0, upper_length * upper_length - along * along))
	pole = pole_hint - start
	pole -= direction * pole.dot(direction)
	if pole.length < 0.001:
		raise RuntimeError(f"invalid pole for {root_name}")
	pole.normalize()
	joint_target = start + direction * along + pole * height
	aim_bone(root, middle.head.copy(), joint_target)
	aim_bone(middle, end.head.copy(), target)
	return joint_target


def to_body(armature, vehicle_point):
	pelvis = armature.pose.bones["Bip01 Pelvis"].head
	return pelvis + (vehicle_point - PELVIS_VEHICLE)


def solve_pose(armature):
	result = {
		"pelvis_vehicle": list(PELVIS_VEHICLE),
		"grips_vehicle": {side: list(point) for side, point in GRIPS.items()},
		"wrist_targets_vehicle": {side: list(point) for side, point in WRISTS.items()},
		"ankle_targets_vehicle": {side: list(point) for side, point in ANKLES.items()},
	}
	foot_directions = {}
	for side, names in LEG_BONES.items():
		foot = armature.pose.bones[names[2]]
		toe = armature.pose.bones[names[3]]
		foot_directions[side] = (toe.head - foot.head).copy()
	hand_directions = {}
	for side, names in ARM_BONES.items():
		hand = armature.pose.bones[names[2]]
		hand_directions[side] = (hand.tail - hand.head).copy()

	for name, degrees in SPINE_LEAN:
		rotate_global(armature.pose.bones[name], degrees, Vector((0.0, -1.0, 0.0)))
	for name, degrees in NECK_COUNTER:
		rotate_global(armature.pose.bones[name], degrees, Vector((0.0, 1.0, 0.0)))

	for side, names in ARM_BONES.items():
		shoulder = armature.pose.bones[names[0]].head.copy()
		out = -1.0 if side == "L" else 1.0
		target = to_body(armature, WRISTS[side])
		pole = shoulder + Vector((0.2, out * 1.2, -1.2))
		solve_chain(armature, names[0], names[1], names[2], target, pole)
		hand = armature.pose.bones[names[2]]
		current = hand.tail - hand.head
		desired = hand_directions[side].normalized() * current.length
		delta = current.rotation_difference(desired)
		set_global_rotation(hand, delta.to_matrix() @ hand.matrix.to_3x3())
		bpy.context.view_layer.update()
	for side, names in LEG_BONES.items():
		hip = armature.pose.bones[names[0]].head.copy()
		out = -1.0 if side == "L" else 1.0
		target = to_body(armature, ANKLES[side])
		pole = hip + Vector((-2.0, out * 0.4, 0.4))
		solve_chain(armature, names[0], names[1], names[2], target, pole)
		foot = armature.pose.bones[names[2]]
		toe = armature.pose.bones[names[3]]
		current = toe.head - foot.head
		desired = foot_directions[side].normalized() * current.length
		delta = current.rotation_difference(desired)
		set_global_rotation(foot, delta.to_matrix() @ foot.matrix.to_3x3())
		bpy.context.view_layer.update()

	def vehicle_point(point):
		return PELVIS_VEHICLE + (point - armature.pose.bones["Bip01 Pelvis"].head)
	for side in ("L", "R"):
		wrist = armature.pose.bones[ARM_BONES[side][2]].head
		ankle = armature.pose.bones[LEG_BONES[side][2]].head
		result[f"wrist_{side}"] = {
			"vehicle": list(vehicle_point(wrist)),
			"error": (vehicle_point(wrist) - WRISTS[side]).length,
		}
		result[f"ankle_{side}"] = {
			"vehicle": list(vehicle_point(ankle)),
			"error": (vehicle_point(ankle) - ANKLES[side]).length,
		}
		result[f"elbow_{side}"] = list(vehicle_point(
			armature.pose.bones[ARM_BONES[side][1]].head))
		result[f"knee_{side}"] = list(vehicle_point(
			armature.pose.bones[LEG_BONES[side][1]].head))
		result[f"toe_{side}"] = list(vehicle_point(
			armature.pose.bones[LEG_BONES[side][3]].head))
		if result[f"wrist_{side}"]["error"] > 0.05:
			raise RuntimeError(f"{side} wrist missed the grip: {result[f'wrist_{side}']}")
		if result[f"ankle_{side}"]["error"] > 0.05:
			raise RuntimeError(f"{side} ankle missed the board: {result[f'ankle_{side}']}")
	result["torso_vehicle"] = {
		name: list(vehicle_point(armature.pose.bones[name].head))
		for name in (
			"Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2",
			"Bip01 Neck", "Bip01 Head",
		)
	}
	return result


def key_pose(armature, frame, basis):
	bpy.context.scene.frame_set(frame)
	for bone in armature.pose.bones:
		bone.matrix_basis = basis[bone.name].copy()
		bone.rotation_mode = "QUATERNION"
		bone.keyframe_insert("rotation_quaternion", frame=frame, group=bone.name)
	armature.pose.bones["Bip01 NonAccum"].keyframe_insert(
		"location", frame=frame, group="Bip01 NonAccum")


def make_action(armature):
	basis = {bone.name: bone.matrix_basis.copy() for bone in armature.pose.bones}
	armature.animation_data_clear()
	action = bpy.data.actions.new(SEQUENCE)
	action["nifanimation.sequence_name"] = SEQUENCE
	action["nifanimation.cycle_type"] = "CYCLE_LOOP"
	armature.animation_data_create()
	armature.animation_data.action = action
	key_pose(armature, 0, basis)
	key_pose(armature, 60, basis)
	bpy.context.scene.frame_start = 0
	bpy.context.scene.frame_end = 60
	bpy.context.scene.render.fps = 30
	bpy.context.scene.frame_set(0)
	bpy.context.view_layer.update()
	return action


def material(name, colour, metallic=0.0):
	result = bpy.data.materials.new(name)
	result.diffuse_color = (*colour, 1.0)
	result.use_nodes = True
	shader = result.node_tree.nodes.get("Principled BSDF")
	shader.inputs["Base Color"].default_value = (*colour, 1.0)
	shader.inputs["Roughness"].default_value = 0.62
	shader.inputs["Metallic"].default_value = metallic
	return result


def sphere(name, location, radius, mat):
	bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=radius, location=location)
	obj = bpy.context.object
	obj.name = name
	obj.data.materials.append(mat)
	return obj


def look_at(obj, target):
	direction = Vector(target) - obj.location
	obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()


def make_preview(armature, body, motorcycle, preview_dir, prefix, views=None, hidden=()):
	bpy.ops.import_scene.nif(filepath=body)
	body_armatures = [obj for obj in bpy.context.scene.objects
		if obj.type == "ARMATURE" and obj != armature]
	if len(body_armatures) != 1:
		raise RuntimeError("vault suit preview did not import one armature")
	body_armature = body_armatures[0]
	suit_meshes = []
	for obj in bpy.context.scene.objects:
		if obj.type != "MESH" or obj.parent != body_armature:
			continue
		obj.parent = armature
		suit_meshes.append(obj)
		for modifier in obj.modifiers:
			if modifier.type == "ARMATURE" and modifier.object == body_armature:
				modifier.object = armature
	bpy.data.objects.remove(body_armature, do_unlink=True)
	before = set(bpy.context.scene.objects)
	bpy.ops.import_scene.nif(filepath=motorcycle)
	vehicle_objects = [obj for obj in bpy.context.scene.objects if obj not in before]
	for obj in vehicle_objects:
		parent = obj
		hide = obj.name.split(".")[0] in HIDDEN_VEHICLE_SHAPES
		while parent and not hide:
			hide = any(parent.name.startswith(name) for name in hidden)
			parent = parent.parent
		if hide:
			obj.hide_render = True
			obj.hide_set(True)
	vehicle_material = material("motorcycle preview", (0.13, 0.16, 0.18), 0.25)
	rider_material = material("rider preview", (0.08, 0.34, 0.82), 0.05)
	for obj in vehicle_objects:
		if obj.type == "MESH":
			obj.data.materials.clear()
			obj.data.materials.append(vehicle_material)
	for obj in suit_meshes:
		obj.data.materials.clear()
		obj.data.materials.append(rider_material)
	target_material = material("targets", (1.0, 0.26, 0.04), 0.0)
	solved_material = material("solved joints", (0.1, 0.9, 0.35), 0.0)

	pelvis = armature.pose.bones["Bip01 Pelvis"].head.copy()
	armature.matrix_world = Matrix.Translation(PELVIS_VEHICLE - pelvis)

	def vehicle_point(point):
		return PELVIS_VEHICLE + (point - pelvis)
	for side in ("L", "R"):
		sphere(f"TargetGrip{side}", GRIPS[side], 0.14, target_material)
		sphere(f"TargetAnkle{side}", ANKLES[side], 0.14, target_material)
		sphere(f"TargetBoard{side}", BOARDS[side], 0.10, target_material)
		sphere(f"SolvedWrist{side}",
			vehicle_point(armature.pose.bones[ARM_BONES[side][2]].head), 0.09,
			solved_material)
		sphere(f"SolvedAnkle{side}",
			vehicle_point(armature.pose.bones[LEG_BONES[side][2]].head), 0.09,
			solved_material)

	bpy.ops.mesh.primitive_plane_add(size=44, location=(0, 0, 0.8))
	ground = bpy.context.object
	ground.name = "PreviewGround"
	ground.data.materials.append(material("ground", (0.07, 0.07, 0.07)))
	bpy.ops.object.light_add(type="AREA", location=(9, -10, 16))
	bpy.context.object.data.energy = 3200
	bpy.context.object.data.shape = "DISK"
	bpy.context.object.data.size = 10
	look_at(bpy.context.object, (0, 0, 5))
	bpy.ops.object.light_add(type="AREA", location=(-8, 7, 12))
	bpy.context.object.data.energy = 2000
	bpy.context.object.data.size = 8
	look_at(bpy.context.object, (0, 0, 5))
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 1000
	scene.render.resolution_y = 800
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.world.color = (0.025, 0.025, 0.025)
	views = views or {
		"side": ((0, -19, 7), (-1.0, 0, 5.2)),
		"threequarter": ((9, -14, 10), (-1.2, 0, 5.4)),
		"front": ((-13, -10, 9), (-0.5, 0, 5.6)),
	}
	for view, (location, target) in views.items():
		bpy.ops.object.camera_add(location=location)
		camera = bpy.context.object
		look_at(camera, target)
		scene.camera = camera
		scene.render.filepath = os.path.join(preview_dir, f"{prefix}-{view}.png")
		bpy.ops.render.render(write_still=True)


def main():
	args = parse_args()
	os.makedirs(args.preview_dir, exist_ok=True)
	clear_scene()
	if args.final_kf:
		armature = import_player(args.skeleton, args.final_kf, SEQUENCE)
		make_preview(armature, args.body, args.motorcycle, args.preview_dir,
			args.preview_prefix)
		print(f"wrote final previews to {args.preview_dir}")
		return
	for path in (args.output, args.blend, args.report):
		if not path:
			raise RuntimeError("build mode needs --template, --output, --blend and --report")
		os.makedirs(os.path.dirname(path), exist_ok=True)
	armature = import_player(args.skeleton, args.template, TEMPLATE_ACTION)
	result = solve_pose(armature)
	make_action(armature)
	select_only(armature)
	bpy.ops.object.mode_set(mode="OBJECT")
	bpy.ops.export_scene.kf(filepath=args.output, scale_correction=0.1)
	make_preview(armature, args.body, args.motorcycle, args.preview_dir,
		args.preview_prefix)
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(result, stream, indent=2)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	print(f"wrote {args.output}, {args.report} and previews")


if __name__ == "__main__":
	try:
		main()
	except Exception:
		import traceback
		traceback.print_exc()
		os._exit(1)
