import argparse
import json
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector


SEQUENCE = "SpecialIdle_DrvWheelchairRider"
SEAT_VEHICLE = Vector((-1.0, 0.0, 2.2))
BODY_TO_VEHICLE = Matrix.Rotation(math.pi * 0.5, 4, "Z")
LEG_TARGET_TO_VEHICLE = Matrix.Rotation(math.pi, 4, "Z")
LEG_BONES = {
	"L": ("Bip01 Thigh.L", "Bip01 Calf.L", "Bip01 Foot.L", "Bip01 Toe0.L"),
	"R": ("Bip01 Thigh.R", "Bip01 Calf.R", "Bip01 Foot.R", "Bip01 Toe0.R"),
}


def parse_args():
	arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--chair-template", required=True)
	parser.add_argument("--wheelchair", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--preview", required=True)
	parser.add_argument("--report", required=True)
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


def import_player(skeleton, chair_template):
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
		filepath=chair_template,
		files=[{"name": os.path.basename(chair_template)}],
	)
	if not armature.animation_data or not armature.animation_data.action:
		raise RuntimeError("chair pose did not bind to the player skeleton")
	if armature.animation_data.action.name != "WheelchairChairTemplate":
		raise RuntimeError(f"unexpected chair action {armature.animation_data.action.name}")
	armature.name = "WheelchairRider"
	bpy.context.scene.frame_set(0)
	bpy.context.view_layer.update()
	return armature


def set_global_rotation(pose_bone, rotation):
	matrix = rotation.to_4x4()
	matrix.translation = pose_bone.head.copy()
	pose_bone.matrix = matrix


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
		raise RuntimeError(f"invalid knee pole for {root_name}")
	pole.normalize()
	knee_target = start + direction * along + pole * height
	aim_bone(root, middle.head.copy(), knee_target)
	aim_bone(middle, end.head.copy(), target)
	return knee_target


def solve_legs(armature):
	origin = armature.pose.bones["Bip01"].head.copy()
	vehicle_targets = {
		"L": Vector((3.2, -1.89, 2.8)),
		"R": Vector((3.2, 1.89, 2.8)),
	}
	targets = {
		side: origin + LEG_TARGET_TO_VEHICLE.inverted() @ (target - SEAT_VEHICLE)
		for side, target in vehicle_targets.items()
	}
	vehicle_poles = {
		"L": Vector((1.5, -1.3, 4.0)),
		"R": Vector((1.5, 1.3, 4.0)),
	}
	poles = {
		side: origin + LEG_TARGET_TO_VEHICLE.inverted() @ (pole - SEAT_VEHICLE)
		for side, pole in vehicle_poles.items()
	}
	desired_foot = LEG_TARGET_TO_VEHICLE.inverted() @ Vector((1.1, 0.0, -0.5))
	knees = {}
	for side, names in LEG_BONES.items():
		thigh_name, calf_name, foot_name, toe_name = names
		foot = armature.pose.bones[foot_name]
		toe = armature.pose.bones[toe_name]
		foot_vector = toe.head - foot.head
		desired_vector = desired_foot.normalized() * foot_vector.length
		delta = foot_vector.rotation_difference(desired_vector)
		foot_rotation = delta.to_matrix() @ foot.matrix.to_3x3()
		knees[side] = solve_chain(
			armature, thigh_name, calf_name, foot_name, targets[side], poles[side])
		set_global_rotation(foot, foot_rotation)
		bpy.context.view_layer.update()
	result = {
		"runtime_pivot": list(origin),
		"seat_vehicle": list(SEAT_VEHICLE),
	}
	for side, names in LEG_BONES.items():
		foot = armature.pose.bones[names[2]]
		toe = armature.pose.bones[names[3]]
		result[side] = {
			"vehicle_target": list(vehicle_targets[side]),
			"ankle_target": list(targets[side]),
			"ankle": list(foot.head),
			"ankle_error": (foot.head - targets[side]).length,
			"knee": list(armature.pose.bones[names[1]].head),
			"knee_target": list(knees[side]),
			"toe": list(toe.head),
		}
		if result[side]["ankle_error"] > 0.03:
			raise RuntimeError(
				f"{side} ankle missed its footplate target: {result[side]}")
	result["torso_vehicle"] = {
		name: list(SEAT_VEHICLE + BODY_TO_VEHICLE @ (
			armature.pose.bones[name].head - origin))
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


def cylinder_between(name, start, end, radius, mat):
	direction = end - start
	bpy.ops.mesh.primitive_cylinder_add(
		vertices=12, radius=radius, depth=direction.length, location=(start + end) * 0.5)
	obj = bpy.context.object
	obj.name = name
	obj.rotation_mode = "QUATERNION"
	obj.rotation_quaternion = Vector((0, 0, 1)).rotation_difference(direction.normalized())
	obj.data.materials.append(mat)
	return obj


def sphere(name, location, radius, mat):
	bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=radius, location=location)
	obj = bpy.context.object
	obj.name = name
	obj.data.materials.append(mat)
	return obj


def look_at(obj, target):
	direction = Vector(target) - obj.location
	obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()


def make_preview(armature, body, wheelchair, preview, seat):
	bpy.ops.import_scene.nif(filepath=body)
	body_armatures = [obj for obj in bpy.context.scene.objects
		if obj.type == "ARMATURE" and obj != armature]
	if len(body_armatures) != 1:
		raise RuntimeError("vault suit preview did not import one armature")
	body_armature = body_armatures[0]
	for obj in bpy.context.scene.objects:
		if obj.type != "MESH" or obj.parent != body_armature:
			continue
		obj.parent = armature
		for modifier in obj.modifiers:
			if modifier.type == "ARMATURE" and modifier.object == body_armature:
				modifier.object = armature
	bpy.data.objects.remove(body_armature, do_unlink=True)
	bpy.ops.import_scene.nif(filepath=wheelchair)
	vehicle_material = material("wheelchair preview", (0.13, 0.16, 0.18), 0.25)
	rider_material = material("rider preview", (0.08, 0.34, 0.82), 0.05)
	for obj in bpy.context.scene.objects:
		if obj.type == "MESH" and not obj.name.startswith("WheelchairRider"):
			obj.data.materials.clear()
			obj.data.materials.append(vehicle_material)
	target_material = material("footplate targets", (1.0, 0.26, 0.04), 0.0)
	origin = armature.pose.bones["Bip01"].head.copy()

	def vehicle_point(point):
		return seat + BODY_TO_VEHICLE @ (point - origin)
	armature.matrix_world = BODY_TO_VEHICLE.copy()
	armature.matrix_world.translation = seat - BODY_TO_VEHICLE @ origin

	preview_bones = {
		"Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2",
		"Bip01 Neck", "Bip01 Head", "Bip01 Thigh.L", "Bip01 Calf.L",
		"Bip01 Foot.L", "Bip01 Toe0.L", "Bip01 Thigh.R", "Bip01 Calf.R",
		"Bip01 Foot.R", "Bip01 Toe0.R",
	}
	for name in sorted(preview_bones):
		bone = armature.pose.bones[name]
		start = vehicle_point(bone.head)
		end = vehicle_point(bone.tail)
		cylinder_between(f"WheelchairRider_{name}", start, end, 0.10, rider_material)
		sphere(f"WheelchairRiderJoint_{name}", start, 0.15, rider_material)
	for side, names in LEG_BONES.items():
		ankle = vehicle_point(armature.pose.bones[names[2]].head)
		toe = vehicle_point(armature.pose.bones[names[3]].head)
		sphere(f"WheelchairTargetAnkle{side}", ankle, 0.20, target_material)
		sphere(f"WheelchairTargetToe{side}", toe, 0.16, target_material)
	bpy.ops.mesh.primitive_plane_add(size=30, location=(0, 0, -0.02))
	ground = bpy.context.object
	ground.name = "PreviewGround"
	ground.data.materials.append(material("ground", (0.07, 0.07, 0.07)))
	bpy.ops.object.light_add(type="AREA", location=(7, -7, 12))
	bpy.context.object.data.energy = 1100
	bpy.context.object.data.shape = "DISK"
	bpy.context.object.data.size = 8
	look_at(bpy.context.object, (0, 0, 4))
	bpy.ops.object.light_add(type="AREA", location=(-6, 5, 8))
	bpy.context.object.data.energy = 700
	bpy.context.object.data.size = 6
	look_at(bpy.context.object, (0, 0, 4))
	bpy.ops.object.camera_add(location=(13, -16, 9))
	camera = bpy.context.object
	look_at(camera, (0, 0, 4.3))
	bpy.context.scene.camera = camera
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 900
	scene.render.resolution_y = 700
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.render.filepath = preview
	scene.world.color = (0.025, 0.025, 0.025)
	bpy.ops.render.render(write_still=True)


def main():
	args = parse_args()
	for path in (args.output, args.blend, args.preview, args.report):
		os.makedirs(os.path.dirname(path), exist_ok=True)
	clear_scene()
	armature = import_player(args.skeleton, args.chair_template)
	result = solve_legs(armature)
	make_action(armature)
	select_only(armature)
	bpy.ops.object.mode_set(mode="OBJECT")
	bpy.ops.export_scene.kf(filepath=args.output, scale_correction=0.1)
	make_preview(armature, args.body, args.wheelchair, args.preview, SEAT_VEHICLE)
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(result, stream, indent=2)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	print(f"wrote {args.output}, {args.preview}, {args.blend}, and {args.report}")


if __name__ == "__main__":
	try:
		main()
	except Exception:
		import traceback
		traceback.print_exc()
		os._exit(1)
