import argparse
import json
import math
import os
import sys

import bpy
from mathutils import Matrix, Quaternion, Vector


SEQUENCE = "SpecialIdle_DrvBicycleRider"
#runtime pivot: RotControl world + rz90(side, fwd, z), ini offsets (0, -26, -8) land the
#actor origin at bicycle model (-26, 0, -8), pose space fwd +y = model +x
ANCHOR = Vector((-26.0, 0.0, -8.0))
PELVIS = Vector((-26.0, 0.0, 72.0))	#saddle top 68.03 at x -29.7, 67.6 at x -26, plus glute clearance
NONACCUM_HEIGHT = 80.0
#grip sockets measured from skeleton.nif SteerAlign chain, transpose convention
GRIP = {
	"L": Vector((-7.207294, 14.347306, 74.881668)),
	"R": Vector((-7.207295, -14.347305, 74.881668)),
}
WRIST_OFFSET = Vector((-3.0, 0.0, 18.0))	#palm wrap plus the in-game seat calibration, tuned by rider screenshots
CRANK = Vector((-8.4804, 0.0, 20.0797))
CRANK_ARM = 13.36	#spindle radius from the Crank_Geometry pedal platform slabs
CRANK_REST_DEG = -45.3	#rest mesh angle of the left crank arm below horizontal
PEDAL_SIDE = 7.0
PEDAL_TOP = 1.8	#platform top plus sole above the spindle axis
FOOT_DIR = Vector((0.96, 0.0, -0.28))	#model-space ankle to ball, toes slightly down
LEAN_DEG = -16.0	#recline tuned in game, brings elbows level with the torso
SPINE_SHARES = (("Bip01 Spine", 0.70), ("Bip01 Spine1", 0.20), ("Bip01 Spine2", 0.10))
GAZE_SHARES = (("Bip01 Neck", 0.3), ("Bip01 Head", 0.7))
LEG_BONES = {
	"L": ("Bip01 Thigh.L", "Bip01 Calf.L", "Bip01 Foot.L", "Bip01 Toe0.L"),
	"R": ("Bip01 Thigh.R", "Bip01 Calf.R", "Bip01 Foot.R", "Bip01 Toe0.R"),
}
ARM_BONES = {
	"L": ("Bip01 UpperArm.L", "Bip01 Forearm.L", "Bip01 Hand.L"),
	"R": ("Bip01 UpperArm.R", "Bip01 Forearm.R", "Bip01 Hand.R"),
}


def parse_args():
	arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--template")
	parser.add_argument("--bicycle", required=True)
	parser.add_argument("--output")
	parser.add_argument("--blend")
	parser.add_argument("--preview-prefix", required=True)
	parser.add_argument("--report")
	parser.add_argument("--kf")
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


def import_player(skeleton, kf_path, action_name):
	bpy.ops.import_scene.nif(filepath=skeleton)
	armatures = [obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE"]
	if len(armatures) != 1 or len(armatures[0].data.bones) != 65:
		raise RuntimeError("vanilla player skeleton did not import as one 65-bone armature")
	armature = armatures[0]
	for obj in list(bpy.context.scene.objects):
		if obj != armature:
			bpy.data.objects.remove(obj, do_unlink=True)
	rest = armature.pose.bones["Bip01"].head
	if (rest - Vector((0.0, 0.0657, 6.7771))).length > 0.01:
		raise RuntimeError("skeleton import convention changed, expected 1:10 scale with no rotation")
	select_only(armature)
	bpy.ops.import_scene.kf(
		filepath=kf_path,
		files=[{"name": os.path.basename(kf_path)}],
	)
	if not armature.animation_data or not armature.animation_data.action:
		raise RuntimeError("pose kf did not bind to the player skeleton")
	if action_name and armature.animation_data.action.name != action_name:
		raise RuntimeError(f"unexpected action {armature.animation_data.action.name}")
	armature.name = "BicycleRider"
	bpy.context.scene.frame_set(0)
	bpy.context.view_layer.update()
	pose = armature.pose.bones
	if pose["Bip01 Hand.L"].head.y >= pose["Bip01 Hand.R"].head.y:
		raise RuntimeError("anatomical left is not at blender -y, convention changed")
	#a reclined torso puts the head near plumb, only a real flip lands far +x
	if pose["Bip01 Head"].head.x >= pose["Bip01 NonAccum"].head.x + 1.0:
		raise RuntimeError("pose does not face blender -x, convention changed")
	return armature


def to_blender(armature, model_point):
	#blender pose faces -x, exporter turns that into engine pose fwd +y, engine
	#pose fwd +y maps to model +x, net blender to model is rz180 about the pelvis
	na = armature.pose.bones["Bip01 NonAccum"].head
	d = (model_point - PELVIS) * 0.1
	return na + Vector((-d.x, -d.y, d.z))


def to_model(armature, blender_point):
	na = armature.pose.bones["Bip01 NonAccum"].head
	d = (blender_point - na) * 10.0
	return PELVIS + Vector((-d.x, -d.y, d.z))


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
		raise RuntimeError(f"invalid bend pole for {root_name}")
	pole.normalize()
	middle_target = start + direction * along + pole * height
	aim_bone(root, middle.head.copy(), middle_target)
	aim_bone(middle, end.head.copy(), target)
	return middle_target


def raise_spine(armature):
	spine = armature.pose.bones["Bip01 Spine"]
	neck = armature.pose.bones["Bip01 Neck"]
	chest = (neck.head - spine.head).normalized()
	before = math.degrees(Vector((0, 0, 1)).angle(chest))
	target = Vector((-math.sin(math.radians(LEAN_DEG)), 0.0, math.cos(math.radians(LEAN_DEG))))
	full = chest.rotation_difference(target)
	for name, share in SPINE_SHARES:
		bone = armature.pose.bones[name]
		part = Quaternion().slerp(full, share)
		set_global_rotation(bone, part.to_matrix() @ bone.matrix.to_3x3())
		bpy.context.view_layer.update()
	inverse = full.inverted()
	for name, share in GAZE_SHARES:
		bone = armature.pose.bones[name]
		part = Quaternion().slerp(inverse, share)
		set_global_rotation(bone, part.to_matrix() @ bone.matrix.to_3x3())
		bpy.context.view_layer.update()
	after = math.degrees(Vector((0, 0, 1)).angle(
		(neck.head - spine.head).normalized()))
	return {"lean_before_deg": before, "lean_target_deg": LEAN_DEG, "lean_after_deg": after,
		"raise_deg": math.degrees(full.angle)}


def pedal_targets():
	forward = CRANK + Vector((CRANK_ARM, 0.0, 0.0))
	back = CRANK - Vector((CRANK_ARM, 0.0, 0.0))
	#left crank forward, right back, pedal platforms level
	return {
		"L": Vector((forward.x, PEDAL_SIDE, forward.z)),
		"R": Vector((back.x, -PEDAL_SIDE, back.z)),
	}


def solve_legs(armature, report):
	spindles = pedal_targets()
	report["pedal_spindles_model"] = {side: list(v) for side, v in spindles.items()}
	report["legs"] = {}
	for side, names in LEG_BONES.items():
		thigh_name, calf_name, foot_name, toe_name = names
		foot = armature.pose.bones[foot_name]
		toe = armature.pose.bones[toe_name]
		foot_length = (toe.head - foot.head).length * 10.0
		spindle = spindles[side]
		ball_model = spindle + Vector((1.0, 0.0, PEDAL_TOP))
		ankle_model = ball_model - FOOT_DIR.normalized() * foot_length
		target = to_blender(armature, ankle_model)
		hip = armature.pose.bones[thigh_name].head.copy()
		pole = to_blender(armature, to_model(armature, hip) + Vector((25.0, 0.0, 8.0)))
		solve_chain(armature, thigh_name, calf_name, foot_name, target, pole)
		desired = to_blender(armature, ball_model) - foot.head
		current = toe.head - foot.head
		delta = current.rotation_difference(desired)
		set_global_rotation(foot, delta.to_matrix() @ foot.matrix.to_3x3())
		bpy.context.view_layer.update()
		error = (foot.head - target).length
		report["legs"][side] = {
			"ankle_target_model": list(ankle_model),
			"ball_target_model": list(ball_model),
			"ankle_model": list(to_model(armature, foot.head)),
			"ball_model": list(to_model(armature, toe.head)),
			"knee_model": list(to_model(armature, armature.pose.bones[calf_name].head)),
			"ankle_error_game": error * 10.0,
		}
		if error > 0.05:
			raise RuntimeError(f"{side} ankle missed the pedal: {report['legs'][side]}")


def solve_arms(armature, report):
	report["arms"] = {}
	for side, names in ARM_BONES.items():
		upper_name, fore_name, hand_name = names
		wrist_model = GRIP[side] + WRIST_OFFSET
		target = to_blender(armature, wrist_model)
		shoulder = armature.pose.bones[upper_name].head.copy()
		outward = -1.0 if side == "L" else 1.0
		#elbows hang down for a bicycle, not bowed out like the donor motorcycle spread
		pole = shoulder + Vector((0.2, outward * -0.5, -3.0))
		solve_chain(armature, upper_name, fore_name, hand_name, target, pole)
		hand = armature.pose.bones[hand_name]
		error = (hand.head - target).length
		report["arms"][side] = {
			"grip_model": list(GRIP[side]),
			"wrist_target_model": list(wrist_model),
			"wrist_model": list(to_model(armature, hand.head)),
			"elbow_model": list(to_model(armature, armature.pose.bones[fore_name].head)),
			"wrist_error_game": error * 10.0,
		}
		if error > 0.05:
			raise RuntimeError(f"{side} wrist missed the grip: {report['arms'][side]}")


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
	return obj


def look_at(obj, target):
	direction = Vector(target) - obj.location
	obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()


def make_preview(armature, body, bicycle, prefix):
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
	existing = set(bpy.context.scene.objects)
	bpy.ops.import_scene.nif(filepath=bicycle)
	bike_objects = [obj for obj in bpy.context.scene.objects if obj not in existing]
	vehicle_material = material("bicycle preview", (0.35, 0.16, 0.08), 0.35)
	rider_material = material("rider preview", (0.08, 0.34, 0.82), 0.05)
	for obj in bike_objects:
		if obj.type == "MESH":
			obj.data.materials.clear()
			obj.data.materials.append(vehicle_material)
		if obj.name.startswith("Crank_Geometry"):
			#rest mesh has the left crank 45 degrees down, level it to match the solved feet
			pivot = Matrix.Translation(Vector(CRANK) * 0.1)
			spin = Matrix.Rotation(math.radians(CRANK_REST_DEG), 4, "Y")
			obj.matrix_world = pivot @ spin @ pivot.inverted() @ obj.matrix_world
	for obj in bpy.context.scene.objects:
		if obj.type == "MESH" and obj.parent == armature:
			obj.data.materials.clear()
			obj.data.materials.append(rider_material)

	na = armature.pose.bones["Bip01 NonAccum"].head.copy()
	placement = Matrix.Rotation(math.pi, 4, "Z")
	placement.translation = Vector(PELVIS) * 0.1 - placement.to_3x3() @ na
	armature.matrix_world = placement

	target_material = material("targets", (1.0, 0.26, 0.04), 0.0)
	for side, grip in GRIP.items():
		sphere(f"TargetGrip{side}", Vector(grip) * 0.1, 0.14, target_material)
	for side, spindle in pedal_targets().items():
		sphere(f"TargetPedal{side}", Vector(spindle) * 0.1, 0.14, target_material)
	sphere("TargetSeat", Vector((PELVIS.x, PELVIS.y, 68.03)) * 0.1, 0.14, target_material)

	bpy.ops.mesh.primitive_plane_add(size=40, location=(0, 0, -0.02))
	ground = bpy.context.object
	ground.name = "PreviewGround"
	ground.data.materials.append(material("ground", (0.07, 0.07, 0.07)))
	bpy.ops.object.light_add(type="AREA", location=(9, -9, 14))
	bpy.context.object.data.energy = 1500
	bpy.context.object.data.shape = "DISK"
	bpy.context.object.data.size = 9
	look_at(bpy.context.object, (-1, 0, 6))
	bpy.ops.object.light_add(type="AREA", location=(-8, 7, 10))
	bpy.context.object.data.energy = 900
	bpy.context.object.data.size = 7
	look_at(bpy.context.object, (-1, 0, 6))

	views = {
		"three-quarter": Vector((14, -14, 10)),
		"side": Vector((0, -20, 7)),
		"front": Vector((18, 0, 8)),
	}
	bpy.ops.object.camera_add(location=views["three-quarter"])
	camera = bpy.context.object
	bpy.context.scene.camera = camera
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 900
	scene.render.resolution_y = 700
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.world.color = (0.025, 0.025, 0.025)
	written = []
	for view, location in views.items():
		camera.location = location
		look_at(camera, (-1.5, 0, 6))
		scene.render.filepath = f"{prefix}-{view}.png"
		bpy.ops.render.render(write_still=True)
		written.append(scene.render.filepath)
	return written


def main():
	args = parse_args()
	clear_scene()
	if args.kf:
		#render mode: pose the skeleton with the finished kf and composite it on the bicycle
		armature = import_player(args.skeleton, args.kf, None)
		written = make_preview(armature, args.body, args.bicycle, args.preview_prefix)
		print("wrote " + ", ".join(written))
		return
	for path in (args.output, args.blend, args.report):
		os.makedirs(os.path.dirname(path), exist_ok=True)
	armature = import_player(args.skeleton, args.template, "J3xSitTemplate")
	report = {
		"anchor_model": list(ANCHOR),
		"pelvis_model": list(PELVIS),
		"nonaccum_height": NONACCUM_HEIGHT,
		"saddle_top_model": [-29.7, 0.0, 68.03],
		"crank_model": list(CRANK),
		"crank_arm": CRANK_ARM,
	}
	report["spine"] = raise_spine(armature)
	solve_legs(armature, report)
	solve_arms(armature, report)
	report["head_model"] = list(to_model(armature, armature.pose.bones["Bip01 Head"].head))
	make_action(armature)
	select_only(armature)
	bpy.ops.object.mode_set(mode="OBJECT")
	bpy.ops.export_scene.kf(filepath=args.output, scale_correction=0.1)
	written = make_preview(armature, args.body, args.bicycle, args.preview_prefix)
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	print(f"wrote {args.output}, {args.report}, " + ", ".join(written))


if __name__ == "__main__":
	try:
		main()
	except Exception:
		import traceback
		traceback.print_exc()
		os._exit(1)
