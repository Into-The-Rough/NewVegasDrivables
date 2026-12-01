import argparse
import json
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector


SEQUENCE = "SpecialIdle_DrvPogoRider"
TEMPLATE_ACTION = "SpecialIdle_DrvMotorcycleRider"
ARM_BONES = {
	"L": ("Bip01 UpperArm.L", "Bip01 Forearm.L", "Bip01 Hand.L"),
	"R": ("Bip01 UpperArm.R", "Bip01 Forearm.R", "Bip01 Hand.R"),
}
LEG_BONES = {
	"L": ("Bip01 Thigh.L", "Bip01 Calf.L", "Bip01 Foot.L", "Bip01 Toe0.L"),
	"R": ("Bip01 Thigh.R", "Bip01 Calf.R", "Bip01 Foot.R", "Bip01 Toe0.R"),
}


def parse_args():
	arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--template")
	parser.add_argument("--pogo", required=True)
	parser.add_argument("--targets-report", required=True)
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


def load_targets(path):
	with open(path, encoding="utf-8") as stream:
		report = json.load(stream)
	targets = report.get("rider_targets", {})
	expected = {"pelvis", "grip_l", "grip_r", "foot_l", "foot_r"}
	if set(targets) != expected:
		raise RuntimeError("pogo build report does not contain the rider target contract")
	result = {name: Vector(point) * 0.1 for name, point in targets.items()}
	if result["grip_l"].y >= 0 or result["grip_r"].y <= 0:
		raise RuntimeError("pogo grip targets are not left/right")
	result["pelvis"].x = 1.2
	return result


def import_player(skeleton, animation, expected_action):
	bpy.ops.import_scene.nif(filepath=skeleton)
	armatures = [obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE"]
	if len(armatures) != 1 or len(armatures[0].data.bones) != 65:
		raise RuntimeError("vanilla player skeleton did not import as one 65-bone armature")
	armature = armatures[0]
	for obj in list(bpy.context.scene.objects):
		if obj != armature:
			bpy.data.objects.remove(obj, do_unlink=True)
	select_only(armature)
	bpy.ops.import_scene.kf(filepath=animation, files=[{"name": os.path.basename(animation)}])
	if not armature.animation_data or not armature.animation_data.action:
		raise RuntimeError("pogo rider source animation did not bind to the player skeleton")
	if armature.animation_data.action.name != expected_action:
		raise RuntimeError(f"unexpected action {armature.animation_data.action.name}")
	armature.name = "PogoRider"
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


def to_body(armature, target, pelvis_target):
	return armature.pose.bones["Bip01 Pelvis"].head + (target - pelvis_target)


def grasp_centre(armature, side):
	centres = []
	for digit in ("Finger2", "Finger3"):
		p, q, r = [armature.pose.bones[f"Bip01 {digit}{suffix}.{side}"].head.copy()
			for suffix in ("", "1", "2")]
		u, v = q - p, r - p
		n = u.cross(v)
		centres.append(p + (u.length_squared * v.cross(n) + v.length_squared * n.cross(u))
			/ (2.0 * n.length_squared))
	return (centres[0] + centres[1]) * 0.5


def solve_pose(armature, targets):
	wrists = {side: armature.pose.bones[names[2]].matrix.to_3x3().copy()
		for side, names in ARM_BONES.items()}
	head_rotation = armature.pose.bones["Bip01 Head"].matrix.to_3x3().copy()
	for name, degrees in (
		("Bip01 Spine", 24.0), ("Bip01 Spine1", 13.0), ("Bip01 Spine2", 4.0)):
		rotate_global(armature.pose.bones[name], degrees, Vector((0.0, 1.0, 0.0)))

	chest = armature.pose.bones["Bip01 Spine2"]
	rotate_global(chest, 4.0, Vector((0.0, 0.0, 1.0)))
	rotate_global(chest, 2.0, Vector((1.0, 0.0, 0.0)))
	for side, drop in (("L", 5.0), ("R", -5.0)):
		rotate_global(armature.pose.bones[f"Bip01 Clavicle.{side}"], drop, Vector((1.0, 0.0, 0.0)))

	set_global_rotation(armature.pose.bones["Bip01 Head"], head_rotation)
	bpy.context.view_layer.update()
	pelvis_target = targets["pelvis"]
	result = {"targets": {name: list(point) for name, point in targets.items()}}
	for side, names in ARM_BONES.items():
		upper_name, forearm_name, hand_name = names
		hand = armature.pose.bones[hand_name]
		hand_rotation = wrists[side]
		set_global_rotation(hand, hand_rotation)
		bpy.context.view_layer.update()
		grasp_offset = grasp_centre(armature, side) - hand.head
		grip = targets["grip_l" if side == "L" else "grip_r"]
		wrist_target = to_body(armature, grip, pelvis_target) - grasp_offset
		shoulder = armature.pose.bones[upper_name].head.copy()
		out = -1.0 if side == "L" else 1.0
		elbow = solve_chain(armature, upper_name, forearm_name, hand_name,
			wrist_target, shoulder + Vector((0.6, out * 1.4, -1.8)))
		set_global_rotation(hand, hand_rotation)
		bpy.context.view_layer.update()
		grasp_vehicle = pelvis_target + (
			grasp_centre(armature, side) - armature.pose.bones["Bip01 Pelvis"].head)
		result[f"grasp_{side}"] = list(grasp_vehicle)
		result[f"elbow_{side}"] = list(pelvis_target + (
			elbow - armature.pose.bones["Bip01 Pelvis"].head))
		result[f"grip_error_{side}"] = (grasp_vehicle - grip).length

	for side, names in LEG_BONES.items():
		thigh_name, calf_name, foot_name, toe_name = names
		foot = armature.pose.bones[foot_name]
		foot_rotation = foot.matrix.to_3x3().copy()
		foot_target = targets["foot_l" if side == "L" else "foot_r"].copy()
		foot_target += Vector((0.45, 0.0, 0.35))
		ankle_target = to_body(armature, foot_target, pelvis_target)
		hip = armature.pose.bones[thigh_name].head.copy()
		out = -1.0 if side == "L" else 1.0
		knee = solve_chain(armature, thigh_name, calf_name, foot_name,
			ankle_target, hip + Vector((-2.5, out * 0.4, -0.5)))
		set_global_rotation(foot, foot_rotation)
		bpy.context.view_layer.update()
		toe_vehicle = pelvis_target + (
			armature.pose.bones[toe_name].head - armature.pose.bones["Bip01 Pelvis"].head)
		result[f"toe_{side}"] = list(toe_vehicle)
		result[f"knee_{side}"] = list(pelvis_target + (
			knee - armature.pose.bones["Bip01 Pelvis"].head))
		result[f"foot_error_{side}"] = (foot.head - ankle_target).length

	for side in ("L", "R"):
		if result[f"grip_error_{side}"] > 0.05:
			raise RuntimeError(f"{side} hand missed the Pogo grip")
		if result[f"foot_error_{side}"] > 0.05:
			raise RuntimeError(f"{side} foot missed the Pogo peg")
	result["torso"] = {name: list(pelvis_target + (
		armature.pose.bones[name].head - armature.pose.bones["Bip01 Pelvis"].head))
		for name in ("Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2",
			"Bip01 Neck", "Bip01 Head")}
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


def look_at(obj, target):
	obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()


def make_preview(armature, body, pogo, targets, preview_dir, prefix):
	suit_meshes = []
	for path in (body, *(os.path.join(os.path.dirname(body), name + ".nif")
			for name in ("lefthand", "righthand", "headhuman"))):
		before = set(bpy.context.scene.objects)
		bpy.ops.import_scene.nif(filepath=path)
		imported = set(bpy.context.scene.objects) - before
		rig, = [obj for obj in imported if obj.type == "ARMATURE"]
		for obj in imported:
			if obj.type == "MESH" and not obj.vertex_groups:
				obj.hide_render = True
				continue
			if obj.type == "MESH" and obj.parent == rig:
				obj.parent = armature
				suit_meshes.append(obj)
				for modifier in obj.modifiers:
					if modifier.type == "ARMATURE" and modifier.object == rig:
						modifier.object = armature
		bpy.data.objects.remove(rig, do_unlink=True)
	before = set(bpy.context.scene.objects)
	bpy.ops.import_scene.nif(filepath=pogo)
	vehicle_objects = [obj for obj in bpy.context.scene.objects if obj not in before]
	vehicle_material = material("pogo preview", (0.13, 0.16, 0.18), 0.25)
	rider_material = material("rider preview", (0.08, 0.34, 0.82), 0.05)
	for obj in vehicle_objects:
		if obj.type == "MESH":
			obj.data.materials.clear()
			obj.data.materials.append(vehicle_material)
	for obj in suit_meshes:
		obj.data.materials.clear()
		obj.data.materials.append(rider_material)

	pelvis = armature.pose.bones["Bip01 Pelvis"].head.copy()
	armature.matrix_world = Matrix.Translation(targets["pelvis"] - pelvis)
	target_material = material("targets", (1.0, 0.26, 0.04))
	solved_material = material("solved joints", (0.1, 0.9, 0.35))
	for side in ("L", "R"):
		grip = targets["grip_l" if side == "L" else "grip_r"]
		foot = targets["foot_l" if side == "L" else "foot_r"]
		sphere(f"TargetGrip{side}", grip, 0.09, target_material)
		sphere(f"TargetFoot{side}", foot, 0.09, target_material)
		finger = grasp_centre(armature, side)
		toe = armature.pose.bones[LEG_BONES[side][3]].head
		sphere(f"SolvedGrip{side}", targets["pelvis"] + (finger - pelvis),
			0.06, solved_material)
		sphere(f"SolvedFoot{side}", targets["pelvis"] + (toe - pelvis),
			0.06, solved_material)

	bpy.ops.mesh.primitive_plane_add(size=30, location=(0, 0, -0.05))
	bpy.context.object.data.materials.append(material("ground", (0.07, 0.07, 0.07)))
	for location, energy, size in (((10, -12, 15), 3000, 9), ((-8, 8, 12), 1800, 7)):
		bpy.ops.object.light_add(type="AREA", location=location)
		bpy.context.object.data.energy = energy
		bpy.context.object.data.size = size
		look_at(bpy.context.object, (0, 0, 6))
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 900
	scene.render.resolution_y = 900
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.world.color = (0.025, 0.025, 0.025)
	views = {
		"side": (1, -16, 7),
		"threequarter": (-12, -15, 9),
		"front": (-16, 0, 7),
	}
	for view, location in views.items():
		bpy.ops.object.camera_add(location=location)
		camera = bpy.context.object
		camera.data.type = "ORTHO"
		camera.data.ortho_scale = 16.0
		look_at(camera, (0, 0, 7.1))
		scene.camera = camera
		scene.render.filepath = os.path.join(preview_dir, f"{prefix}-{view}.png")
		bpy.ops.render.render(write_still=True)


def main():
	args = parse_args()
	os.makedirs(args.preview_dir, exist_ok=True)
	targets = load_targets(args.targets_report)
	clear_scene()
	if args.final_kf:
		armature = import_player(args.skeleton, args.final_kf, SEQUENCE)
		make_preview(armature, args.body, args.pogo, targets,
			args.preview_dir, args.preview_prefix)
		print(f"wrote final Pogo previews to {args.preview_dir}")
		return
	for path in (args.template, args.output, args.blend, args.report):
		if not path:
			raise RuntimeError("build mode needs template, output, blend and report")
	armature = import_player(args.skeleton, args.template, TEMPLATE_ACTION)
	result = solve_pose(armature, targets)
	make_action(armature)
	select_only(armature)
	bpy.ops.export_scene.kf(filepath=args.output, scale_correction=0.1)
	make_preview(armature, args.body, args.pogo, targets,
		args.preview_dir, args.preview_prefix)
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(result, stream, indent=2)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	print(f"wrote {args.output}, {args.report} and Pogo previews")


if __name__ == "__main__":
	try:
		main()
	except Exception:
		import traceback
		traceback.print_exc()
		os._exit(1)
