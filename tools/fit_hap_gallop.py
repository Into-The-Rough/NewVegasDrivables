import argparse
import configparser
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT.parent / "MorbidMotionsFNV/tools"))
import render_hap_horse_rider_composite as composite
from retarget_to_fnv import _apply_arm_ik_targets, _apply_chain_ik_targets, _action_fcurves
from horse_gait_smoothing import body_offsets


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--rider-kf", required=True)
	parser.add_argument("--horse-kf", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--seat-rise", type=float, default=11.5)
	parser.add_argument("--ankle-half-width", type=float)
	parser.add_argument("--smooth-bounce", action="store_true")
	parser.add_argument("--paired-clamp", action="store_true")
	args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
	if args.ankle_half_width is not None and (not math.isfinite(args.ankle_half_width) or args.ankle_half_width <= 0):
		parser.error("ankle half width must be finite and positive")
	if args.paired_clamp and args.smooth_bounce:
		parser.error("periodic bounce smoothing is only for looping gaits")
	for obj in list(bpy.data.objects):
		bpy.data.objects.remove(obj, do_unlink=True)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0
	scene.render.fps = 30
	horse_root = ROOT / "assets/work/hap-horse-spike/creature"
	horse, _ = composite.import_rider(str(horse_root / "skeleton.nif"), str(horse_root / "horse.nif"))
	horse_action = composite.import_kf(horse, args.horse_kf)
	horse_idle = composite.import_kf(horse, str(horse_root / "mtidle.kf"))
	sources = ROOT / "assets/work/wheelchair/rider_sources"
	rider, _ = composite.import_rider(str(sources / "vanilla_skeleton.nif"), str(sources / "vanilla_vaultsuit.nif"))
	clip = composite.import_kf(rider, args.rider_kf)
	idle = composite.import_kf(rider, str(ROOT / "mod/meshes/characters/_male/idleanims/drivables/horse_pack/SpecialIdle_DrvHorse_Rider_Idle.kf"))
	yaw = composite.rider_forward(rider, idle)[0] + math.pi / 2
	config = configparser.ConfigParser(interpolation=None, strict=False)
	config.read(ROOT / "config/NewVegasDrivables.ini")
	profile = config["Vehicle21"]
	trim = Vector(tuple(profile.getfloat(name) for name in
		("fRiderSideOffset", "fRiderFwdOffset", "fRiderZOffset")))
	idle_basis = composite.sample_basis(rider, idle, composite.frame_range(idle)[0])
	composite.apply_basis(rider, idle_basis)
	horse.animation_data.action = horse_idle
	composite.set_scene_frame(composite.frame_range(horse_idle)[0])
	rotation = Matrix.Rotation(yaw, 4, "Z")
	idle_seat = composite.bone_point(horse, profile["sMountNode"]) + trim + rotation.to_3x3() @ (
		rider.pose.bones["Bip01 Pelvis"].head - rider.pose.bones[composite.RIDER_ANCHOR].head)
	seat_local = horse.pose.bones["Bip01 Spine1"].matrix.inverted() @ idle_seat
	start, end = composite.frame_range(clip)
	horse_start, horse_end = composite.frame_range(horse_action)
	subdivisions = 4 if args.smooth_bounce else 1
	count = round(end - start) * subdivisions + 1
	controlled = {curve.data_path.split('"')[1] for curve in _action_fcurves(clip)}
	chains = {side: tuple(f"Bip01 {bone}.{side}" for bone in ("Thigh", "Calf", "Foot")) for side in ("L", "R")}
	placement = rotation.copy()
	placement.translation = composite.bone_point(horse, profile["sMountNode"]) + trim \
		- placement.to_3x3() @ rider.pose.bones[composite.RIDER_ANCHOR].head
	to_local = placement.inverted()
	pelvis = idle_seat + Vector((0, 0, args.seat_rise))
	for name in ("Bip01 Pelvis", "Bip01 Spine"):
		bone = rider.pose.bones[name]
		matrix = bone.matrix.copy()
		matrix.translation += placement.to_3x3().inverted() @ Vector((0, 0, args.seat_rise))
		bone.matrix = matrix
	bpy.context.view_layer.update()
	feet, knees, sides = {}, {}, {}
	ankle_half_width = args.ankle_half_width if args.ankle_half_width is not None else (28.5 if args.smooth_bounce else 27)
	for side in ("L", "R"):
		foot = placement @ rider.pose.bones[f"Bip01 Foot.{side}"].head
		sign = 1 if foot.x > pelvis.x else -1
		sides[side] = sign
		feet[side] = to_local @ (pelvis + Vector((sign * ankle_half_width, 5, -52)))
		hip = placement @ rider.pose.bones[f"Bip01 Thigh.{side}"].head
		knees[side] = to_local @ ((hip + placement @ feet[side]) * 0.5 + Vector((sign * 40, 15, 0)))
		bone = rider.pose.bones[f"Bip01 Foot.{side}"]
		toe = rider.pose.bones[f"Bip01 Toe0.{side}"]
		forward = placement.to_3x3().inverted() @ Vector((0, 1, 0))
		delta = (toe.head - bone.head).rotation_difference(forward)
		matrix = (delta.to_matrix() @ bone.matrix.to_3x3().normalized()).to_4x4()
		matrix.translation = bone.head
		bone.matrix = matrix
		bpy.context.view_layer.update()
	_apply_chain_ik_targets(rider, controlled, chains, feet, knees)
	lower_names = ["Bip01 Pelvis"] + [f"Bip01 {bone}.{side}" for side in ("L", "R")
		for bone in ("Thigh", "Calf", "Foot", "Toe0")]
	#solve the native legs once, then carry that stance with the horse's back
	back_inverse = horse.pose.bones["Bip01 Spine1"].matrix.inverted()
	stance = {name: back_inverse @ placement @ rider.pose.bones[name].matrix for name in lower_names}
	heights = []
	def horse_frame(index):
		phase = index / (count - 1)
		return horse_start + (phase if args.paired_clamp else phase % 1) * (horse_end - horse_start)

	for index in range(count):
		horse.animation_data.action = horse_action
		composite.set_scene_frame(horse_frame(index))
		heights.append((horse.pose.bones["Bip01 Spine1"].matrix @ stance["Bip01 Pelvis"]).translation.z)
	offsets = body_offsets(heights, subdivisions, 0.75) if args.smooth_bounce else [0.0] * count
	action = bpy.data.actions.new(Path(args.rider_kf).stem)
	action.use_frame_range = True
	action.frame_start, action.frame_end = 0, (count - 1) / subdivisions
	action["nifanimation.sequence_name"] = Path(args.rider_kf).stem
	cycle = "CYCLE_CLAMP" if args.paired_clamp else "CYCLE_LOOP"
	action["nifanimation.cycle_type"] = cycle
	action.nifanimation.cycle_type = cycle
	scene.frame_start, scene.frame_end = 0, round((count - 1) / subdivisions)
	previous = {}
	rows = []
	for index in range(count):
		basis = composite.sample_basis(rider, clip, start + index / subdivisions)
		horse.animation_data.action = horse_action
		composite.set_scene_frame(horse_frame(index))
		composite.apply_basis(rider, basis)
		placement = Matrix.Rotation(yaw, 4, "Z")
		placement.translation = composite.bone_point(horse, profile["sMountNode"]) + trim \
			- placement.to_3x3() @ rider.pose.bones[composite.RIDER_ANCHOR].head
		to_local = placement.inverted()
		wrists = {side: rider.pose.bones[f"Bip01 Hand.{side}"].head.copy() for side in ("L", "R")}
		for side, wrist in wrists.items():
			wrist += placement.to_3x3().inverted() @ Vector((sides[side] * 1.5, 0, 2))
		elbows = {side: rider.pose.bones[f"Bip01 Forearm.{side}"].head.copy() for side in ("L", "R")}
		pelvis = placement @ rider.pose.bones["Bip01 Pelvis"].head
		back = horse.pose.bones["Bip01 Spine1"].matrix
		seated = back @ seat_local
		desired_pelvis = (back @ stance["Bip01 Pelvis"]).translation
		vertical = Vector((0, 0, offsets[index]))
		desired_pelvis += vertical
		shift = desired_pelvis - pelvis
		if args.paired_clamp:
			#the jump leans relative to the back; the runtime seat follows translation only
			turn = back.to_3x3() @ back_inverse.to_3x3()
			for side in ("L", "R"):
				wrists[side] = to_local @ (desired_pelvis + turn @ (placement @ wrists[side] - pelvis))
				elbows[side] = to_local @ (desired_pelvis + turn @ (placement @ elbows[side] - pelvis))
		horizontal = placement.to_3x3().inverted() @ Vector((shift.x, shift.y, 0))
		if not args.paired_clamp:
			for wrist in wrists.values():
				wrist += horizontal
		bone = rider.pose.bones["Bip01 Spine"]
		matrix = bone.matrix.copy()
		if args.paired_clamp:
			world = placement @ matrix
			matrix = (to_local.to_3x3() @ turn @ world.to_3x3()).to_4x4()
			matrix.translation = to_local @ (desired_pelvis + turn @ (world.translation - pelvis))
		else:
			matrix.translation += placement.to_3x3().inverted() @ shift
		bone.matrix = matrix
		bpy.context.view_layer.update()
		for name in lower_names:
			matrix = back @ stance[name]
			matrix.translation += vertical
			rider.pose.bones[name].matrix = to_local @ matrix
			bpy.context.view_layer.update()
		_apply_arm_ik_targets(rider, controlled, wrists, elbows)
		rows.append({"seconds": index / (30 * subdivisions), "lift": shift.z, "seat_rise": args.seat_rise,
			"subdivisions": subdivisions, "bounce_scale": 0.75 if args.smooth_bounce else 1,
			"ankle_half_width": ankle_half_width,
			"smooth_bounce": args.smooth_bounce, "body_offset": offsets[index], "original_height": heights[index],
			"seated_reference": list(seated),
			"points": {name: list(placement @ rider.pose.bones[name].head) for name in
				("Bip01 Pelvis", "Bip01 Hand.R", "Bip01 Foot.L", "Bip01 Foot.R")},
			"ankle_targets": {side: list((back @ stance[f"Bip01 Foot.{side}"]).translation + vertical) for side in ("L", "R")}})
		rider.animation_data.action = action
		for name in controlled:
			bone = rider.pose.bones[name]
			q = bone.rotation_quaternion.copy()
			if name in previous and q.dot(previous[name]) < 0:
				q.negate()
				bone.rotation_quaternion = q
			previous[name] = q
			bone.keyframe_insert("rotation_quaternion", frame=index / subdivisions, group=name)
			if name in ("Bip01 Pelvis", "Bip01 Spine"):
				bone.keyframe_insert("location", frame=index / subdivisions, group=name)
		rider.animation_data.action = None
	for curve in _action_fcurves(action):
		for key in curve.keyframe_points:
			key.interpolation = "LINEAR"
	rider.animation_data.action = action
	composite.select_only(rider)
	composite.set_scene_frame(0)
	bpy.ops.export_scene.kf(filepath=args.output, use_selected=True, scale_correction=0.1)
	Path(args.output).with_suffix(".json").write_text(json.dumps(rows, indent=2) + "\n")


if __name__ == "__main__":
	main()
