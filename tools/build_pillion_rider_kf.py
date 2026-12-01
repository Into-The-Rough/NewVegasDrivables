import argparse
import json
import os
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(__file__))
import build_motorcycle_rider_kf as rider


SEQUENCE = "SpecialIdle_DrvPillion"
SOURCE_SEQUENCE = "SpecialIdle_DrvMotorcycleRider"
WRISTS = {
	"L": Vector((-2.70, -0.90, 8.00)),
	"R": Vector((-2.70, 0.90, 8.00)),
}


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


def solve_pose(armature):
	result = {"wrist_targets_vehicle": {
		side: list(point) for side, point in WRISTS.items()}}
	hand_rotations = {
		side: armature.pose.bones[names[2]].matrix.to_3x3().copy()
		for side, names in rider.ARM_BONES.items()
	}
	for side, names in rider.ARM_BONES.items():
		shoulder = armature.pose.bones[names[0]].head.copy()
		out = -1.0 if side == "L" else 1.0
		target = rider.to_body(armature, WRISTS[side])
		elbow = rider.solve_chain(armature, names[0], names[1], names[2],
			target, shoulder + Vector((0.3, out * 1.2, -1.8)))
		rider.set_global_rotation(armature.pose.bones[names[2]], hand_rotations[side])
		bpy.context.view_layer.update()
		pelvis = armature.pose.bones["Bip01 Pelvis"].head
		wrist = armature.pose.bones[names[2]].head
		result[f"wrist_{side}"] = list(rider.PELVIS_VEHICLE + (wrist - pelvis))
		result[f"elbow_{side}"] = list(rider.PELVIS_VEHICLE + (elbow - pelvis))
		result[f"wrist_error_{side}"] = (
			rider.PELVIS_VEHICLE + (wrist - pelvis) - WRISTS[side]).length
		if result[f"wrist_error_{side}"] > 0.05:
			raise RuntimeError(f"{side} wrist missed the pillion hold")
	return result


def prepare_preview():
	rider.SEQUENCE = SEQUENCE
	rider.GRIPS = WRISTS
	rider.WRISTS = WRISTS


def main():
	args = parse_args()
	os.makedirs(args.preview_dir, exist_ok=True)
	rider.clear_scene()
	prepare_preview()
	if args.final_kf:
		armature = rider.import_player(args.skeleton, args.final_kf, SEQUENCE)
		rider.make_preview(armature, args.body, args.motorcycle,
			args.preview_dir, args.preview_prefix)
		print(f"wrote final previews to {args.preview_dir}")
		return
	for path in (args.template, args.output, args.blend, args.report):
		if not path:
			raise RuntimeError("build mode needs template, output, blend and report")
	armature = rider.import_player(args.skeleton, args.template, SOURCE_SEQUENCE)
	result = solve_pose(armature)
	rider.make_action(armature)
	rider.select_only(armature)
	bpy.ops.object.mode_set(mode="OBJECT")
	bpy.ops.export_scene.kf(filepath=args.output, scale_correction=0.1)
	rider.make_preview(armature, args.body, args.motorcycle,
		args.preview_dir, args.preview_prefix)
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
