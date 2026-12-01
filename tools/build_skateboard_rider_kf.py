import argparse
import math
import os
import sys

import bpy
from mathutils import Matrix


def parse_args():
	args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--idle", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--blend", required=True)
	return parser.parse_args(args)


def select_only(obj):
	bpy.ops.object.select_all(action="DESELECT")
	obj.hide_set(False)
	obj.select_set(True)
	bpy.context.view_layer.objects.active = obj


def key_pose(armature, frame, rotations):
	bpy.context.scene.frame_set(frame)
	for bone in armature.pose.bones:
		bone.matrix_basis = Matrix.Identity(4)
		bone.rotation_mode = "QUATERNION"
		bone.rotation_quaternion = rotations[bone.name]
		bone.keyframe_insert("rotation_quaternion", frame=frame, group=bone.name)
	non_accum = armature.pose.bones["Bip01 NonAccum"]
	non_accum.location = (0, 0, 0)
	non_accum.keyframe_insert("location", frame=frame, group=non_accum.name)


def main():
	args = parse_args()
	os.makedirs(os.path.dirname(args.output), exist_ok=True)
	os.makedirs(os.path.dirname(args.blend), exist_ok=True)
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	for action in list(bpy.data.actions):
		bpy.data.actions.remove(action)

	bpy.ops.import_scene.nif(filepath=args.skeleton)
	armatures = [obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE"]
	if len(armatures) != 1 or len(armatures[0].data.bones) != 65:
		raise RuntimeError("vanilla player skeleton did not import as one 65-bone armature")
	armature = armatures[0]
	for obj in list(bpy.context.scene.objects):
		if obj != armature:
			bpy.data.objects.remove(obj, do_unlink=True)
	select_only(armature)
	bpy.ops.import_scene.kf(
		filepath=args.idle,
		files=[{"name": os.path.basename(args.idle)}],
	)
	if not armature.animation_data or not armature.animation_data.action:
		raise RuntimeError("vanilla standing idle did not bind to the player skeleton")
	bpy.context.scene.frame_set(0)
	bpy.context.view_layer.update()
	rotations = {
		bone.name: bone.matrix_basis.to_quaternion().normalized()
		for bone in armature.pose.bones
	}
	for name in ("Bip01 UpperArm.L", "Bip01 UpperArm.R"):
		if rotations[name].angle < math.radians(15):
			raise RuntimeError(f"{name} remained in the bind pose")

	armature.animation_data_clear()
	action = bpy.data.actions.new("SpecialIdle_DrvSkateboardRider")
	action["nifanimation.sequence_name"] = "SpecialIdle_DrvSkateboardRider"
	action["nifanimation.cycle_type"] = "CYCLE_LOOP"
	armature.animation_data_create()
	armature.animation_data.action = action
	key_pose(armature, 0, rotations)
	key_pose(armature, 60, rotations)
	bpy.context.scene.frame_start = 0
	bpy.context.scene.frame_end = 60
	bpy.context.scene.render.fps = 30
	bpy.context.scene.frame_set(0)
	bpy.context.view_layer.update()
	select_only(armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	bpy.ops.export_scene.kf(filepath=args.output, scale_correction=0.1)
	print(f"wrote {args.output}")


if __name__ == "__main__":
	main()
