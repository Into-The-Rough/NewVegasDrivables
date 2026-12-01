import argparse
import json
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector


SEQUENCE = "SpecialIdle_DrvChariotRider"
VARIANT_SUFFIX = {"": "", "left": "Left", "right": "Right"}
TEMPLATE_ACTION = "SpecialIdle_DrvMotorcycleRider"
ARM_BONES = {
	"L": ("Bip01 UpperArm.L", "Bip01 Forearm.L", "Bip01 Hand.L", "Bip01 Finger1.L"),
	"R": ("Bip01 UpperArm.R", "Bip01 Forearm.R", "Bip01 Hand.R", "Bip01 Finger1.R"),
}
LEG_BONES = {
	"L": ("Bip01 Thigh.L", "Bip01 Calf.L", "Bip01 Foot.L", "Bip01 Toe0.L"),
	"R": ("Bip01 Thigh.R", "Bip01 Calf.R", "Bip01 Foot.R", "Bip01 Toe0.R"),
}
#upright driver with a slight forward lean into the reins
SPINE_LEAN = (("Bip01 Spine", 7.0), ("Bip01 Spine1", 4.0), ("Bip01 Spine2", 2.0))


def parse_args():
	arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--template")
	parser.add_argument("--vehicle", required=True)
	parser.add_argument("--targets-report", required=True)
	parser.add_argument("--output")
	parser.add_argument("--blend")
	parser.add_argument("--preview-dir", required=True)
	parser.add_argument("--preview-prefix", default="solve")
	parser.add_argument("--report")
	parser.add_argument("--final-kf")
	parser.add_argument("--variant", default="", choices=sorted(VARIANT_SUFFIX))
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


def load_targets(path, variant=""):
	with open(path, encoding="utf-8") as stream:
		report = json.load(stream)
	targets = report.get("rider_targets" + (f"_{variant}" if variant else ""), {})
	expected = {"pelvis", "grip_l", "grip_r", "foot_l", "foot_r"}
	if set(targets) != expected:
		raise RuntimeError("chariot build report does not contain the rider target contract")
	result = {name: Vector(point) * 0.1 for name, point in targets.items()}
	#vehicle space, +x forward and +y the rider's left
	if result["grip_l"].y <= 0 or result["grip_r"].y >= 0:
		raise RuntimeError("chariot grip targets are not left/right")
	global SEQUENCE
	SEQUENCE = "SpecialIdle_DrvChariotRider" + VARIANT_SUFFIX[variant]
	if result["grip_l"].x <= result["pelvis"].x:
		raise RuntimeError("chariot grips are not ahead of the pelvis")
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
		raise RuntimeError("chariot rider source animation did not bind to the player skeleton")
	if armature.animation_data.action.name != expected_action:
		raise RuntimeError(f"unexpected action {armature.animation_data.action.name}")
	armature.name = "ChariotRider"
	bpy.context.scene.frame_set(0)
	bpy.context.view_layer.update()
	return armature


class Frame:
	"""Maps vehicle-space offsets onto the posed template's own forward and left axes,
	the template pose decides where the rider faces and the KF root keys carry that
	facing into the game, so the solve only needs offsets to agree with the body."""

	def __init__(self, armature):
		bones = armature.pose.bones
		forward = Vector((0.0, 0.0, 0.0))
		for side in ("L", "R"):
			forward += bones[LEG_BONES[side][3]].head - bones[LEG_BONES[side][2]].head
		forward.z = 0.0
		left = bones["Bip01 Thigh.L"].head - bones["Bip01 Thigh.R"].head
		left.z = 0.0
		if forward.length < 0.01 or left.length < 0.01:
			raise RuntimeError("cannot read the template facing from its feet and hips")
		self.up = Vector((0.0, 0.0, 1.0))
		self.forward = forward.normalized()
		#the hips only confirm the side, an orthonormal basis keeps the offsets exact
		self.left = self.up.cross(self.forward).normalized()
		if self.left.dot(left.normalized()) < 0.9:
			raise RuntimeError("template feet and hips disagree about the rider's facing")

	def offset(self, vehicle_offset):
		return self.forward * vehicle_offset.x + self.left * vehicle_offset.y \
			+ self.up * vehicle_offset.z

	def yaw_to_vehicle(self):
		#rotation taking the armature's forward onto vehicle +x
		return -math.atan2(self.forward.y, self.forward.x)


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


def solve_pose(armature, targets):
	frame = Frame(armature)
	pelvis_bone = armature.pose.bones["Bip01 Pelvis"]
	pelvis_target = targets["pelvis"]

	def to_body(target):
		return pelvis_bone.head + frame.offset(target - pelvis_target)

	def to_vehicle(position):
		delta = position - pelvis_bone.head
		return pelvis_target + Vector((delta.dot(frame.forward), delta.dot(frame.left), delta.z))

	#the template is a seated slouch and the spine hangs off NonAccum, not the pelvis,
	#so the whole torso goes back to the skeleton's standing rest before the lean
	for name in ("Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2",
			"Bip01 Neck", "Bip01 Neck1", "Bip01 Head", "Bip01 Clavicle.L", "Bip01 Clavicle.R"):
		armature.pose.bones[name].matrix_basis = Matrix.Identity(4)
	bpy.context.view_layer.update()
	neck = armature.pose.bones["Bip01 Neck"]
	torso = neck.head - pelvis_bone.head
	tilt = math.degrees(math.atan2(torso.dot(frame.forward), torso.z))
	if abs(tilt) > 15.0:
		raise RuntimeError(f"rest torso is not upright, tilt {tilt:.1f}")
	head_before = armature.pose.bones["Bip01 Head"].head.copy()
	for name, degrees in SPINE_LEAN:
		rotate_global(armature.pose.bones[name], degrees, frame.left)
	if (armature.pose.bones["Bip01 Head"].head - head_before).dot(frame.forward) < 0:
		for name, degrees in SPINE_LEAN:
			rotate_global(armature.pose.bones[name], -2.0 * degrees, frame.left)

	result = {"targets": {name: list(point) for name, point in targets.items()},
		"frame": {"forward": list(frame.forward), "left": list(frame.left)}}
	for side, names in ARM_BONES.items():
		upper_name, forearm_name, hand_name, finger_name = names
		hand = armature.pose.bones[hand_name]
		finger = armature.pose.bones[finger_name]
		finger_offset = finger.head - hand.head
		hand_rotation = hand.matrix.to_3x3().copy()
		grip = targets["grip_l" if side == "L" else "grip_r"]
		wrist_target = to_body(grip) - finger_offset
		shoulder = armature.pose.bones[upper_name].head.copy()
		out = 1.0 if side == "L" else -1.0
		#elbows hang down and a little out, the way reins are held at waist height
		elbow = solve_chain(armature, upper_name, forearm_name, hand_name,
			wrist_target, shoulder + frame.offset(Vector((-0.4, out * 1.4, -1.6))))
		set_global_rotation(hand, hand_rotation)
		bpy.context.view_layer.update()
		finger_vehicle = to_vehicle(armature.pose.bones[finger_name].head)
		result[f"finger_{side}"] = list(finger_vehicle)
		result[f"elbow_{side}"] = list(to_vehicle(elbow))
		result[f"grip_error_{side}"] = (finger_vehicle - grip).length

	for side, names in LEG_BONES.items():
		thigh_name, calf_name, foot_name, toe_name = names
		foot = armature.pose.bones[foot_name]
		toe = armature.pose.bones[toe_name]
		toe_offset = toe.head - foot.head
		foot_rotation = foot.matrix.to_3x3().copy()
		foot_target = targets["foot_l" if side == "L" else "foot_r"].copy()
		foot_target.z += 0.1
		ankle_target = to_body(foot_target) - toe_offset
		hip = armature.pose.bones[thigh_name].head.copy()
		out = 1.0 if side == "L" else -1.0
		knee = solve_chain(armature, thigh_name, calf_name, foot_name,
			ankle_target, hip + frame.offset(Vector((1.8, out * 0.3, -0.5))))
		set_global_rotation(foot, foot_rotation)
		bpy.context.view_layer.update()
		toe_vehicle = to_vehicle(armature.pose.bones[toe_name].head)
		result[f"toe_{side}"] = list(toe_vehicle)
		result[f"knee_{side}"] = list(to_vehicle(knee))
		result[f"foot_error_{side}"] = (toe_vehicle - foot_target).length

	result["shoulders"] = {side: list(to_vehicle(armature.pose.bones[ARM_BONES[side][0]].head))
		for side in ("L", "R")}
	for side in ("L", "R"):
		if result[f"grip_error_{side}"] > 0.05 or result[f"foot_error_{side}"] > 0.05:
			print(json.dumps(result, indent=1))
		if result[f"grip_error_{side}"] > 0.05:
			raise RuntimeError(f"{side} hand missed the chariot reins by {result[f'grip_error_{side}']:.3f}")
		if result[f"foot_error_{side}"] > 0.05:
			raise RuntimeError(f"{side} foot missed the chariot deck by {result[f'foot_error_{side}']:.3f}")
	result["torso"] = {name: list(to_vehicle(armature.pose.bones[name].head))
		for name in ("Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2",
			"Bip01 Neck", "Bip01 Head")}
	return result, frame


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


def make_preview(armature, body, vehicle, targets, preview_dir, prefix):
	frame = Frame(armature)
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
	bpy.ops.import_scene.nif(filepath=vehicle)
	vehicle_objects = [obj for obj in bpy.context.scene.objects if obj not in before]
	vehicle_material = material("chariot preview", (0.13, 0.16, 0.18), 0.25)
	rider_material = material("rider preview", (0.08, 0.34, 0.82), 0.05)
	for obj in vehicle_objects:
		if obj.type == "MESH":
			obj.data.materials.clear()
			obj.data.materials.append(vehicle_material)
	for obj in suit_meshes:
		obj.data.materials.clear()
		obj.data.materials.append(rider_material)

	#turn the posed rider to face vehicle +x and drop its pelvis on the target
	pelvis = armature.pose.bones["Bip01 Pelvis"].head.copy()
	yaw = Matrix.Rotation(frame.yaw_to_vehicle(), 4, "Z")
	armature.matrix_world = Matrix.Translation(targets["pelvis"]) @ yaw @ Matrix.Translation(-pelvis)
	bpy.context.view_layer.update()
	target_material = material("targets", (1.0, 0.26, 0.04))
	solved_material = material("solved joints", (0.1, 0.9, 0.35))
	for side in ("L", "R"):
		grip = targets["grip_l" if side == "L" else "grip_r"]
		foot = targets["foot_l" if side == "L" else "foot_r"]
		sphere(f"TargetGrip{side}", grip, 0.09, target_material)
		sphere(f"TargetFoot{side}", foot, 0.09, target_material)
		finger = armature.matrix_world @ armature.pose.bones[ARM_BONES[side][3]].head
		toe = armature.matrix_world @ armature.pose.bones[LEG_BONES[side][3]].head
		sphere(f"SolvedGrip{side}", finger, 0.06, solved_material)
		sphere(f"SolvedFoot{side}", toe, 0.06, solved_material)

	centre = targets["pelvis"].copy()
	centre.z = targets["foot_l"].z + 5.5
	bpy.ops.mesh.primitive_plane_add(size=80, location=(centre.x, 0, -0.05))
	bpy.context.object.data.materials.append(material("ground", (0.07, 0.07, 0.07)))
	for offset, energy, size in (((10, -12, 15), 3000, 9), ((-8, 8, 12), 1800, 7)):
		bpy.ops.object.light_add(type="AREA", location=centre + Vector(offset))
		bpy.context.object.data.energy = energy
		bpy.context.object.data.size = size
		look_at(bpy.context.object, centre)
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 900
	scene.render.resolution_y = 900
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.world.color = (0.025, 0.025, 0.025)
	views = {
		"side": ((1, -16, 7), (0, 0, 0)),
		"threequarter": ((12, -12, 9), (0, 0, 0)),
		"front": ((16, 2, 8), (0, 0, 0)),
	}
	for view, (location, target) in views.items():
		bpy.ops.object.camera_add(location=centre + Vector(location))
		camera = bpy.context.object
		look_at(camera, centre + Vector(target))
		scene.camera = camera
		scene.render.filepath = os.path.join(preview_dir, f"{prefix}-{view}.png")
		bpy.ops.render.render(write_still=True)


def main():
	args = parse_args()
	os.makedirs(args.preview_dir, exist_ok=True)
	targets = load_targets(args.targets_report, args.variant)
	clear_scene()
	if args.final_kf:
		armature = import_player(args.skeleton, args.final_kf, SEQUENCE)
		make_preview(armature, args.body, args.vehicle, targets,
			args.preview_dir, args.preview_prefix)
		print(f"wrote final chariot rider previews to {args.preview_dir}")
		return
	for path in (args.template, args.output, args.blend, args.report):
		if not path:
			raise RuntimeError("build mode needs template, output, blend and report")
	armature = import_player(args.skeleton, args.template, TEMPLATE_ACTION)
	result, frame = solve_pose(armature, targets)
	make_action(armature)
	select_only(armature)
	bpy.ops.export_scene.kf(filepath=args.output, scale_correction=0.1)
	make_preview(armature, args.body, args.vehicle, targets,
		args.preview_dir, args.preview_prefix)
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(result, stream, indent=2)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	print(f"wrote {args.output}, {args.report} and chariot rider previews")


if __name__ == "__main__":
	try:
		main()
	except Exception:
		import traceback
		traceback.print_exc()
		os._exit(1)
