import argparse
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))

from build_wheelchair_rider_kf import (
	SEAT_VEHICLE,
	clear_scene,
	make_preview,
	select_only,
)


def parse_args():
	arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--kf", required=True)
	parser.add_argument("--wheelchair", required=True)
	parser.add_argument("--preview", required=True)
	return parser.parse_args(arguments)


def main():
	args = parse_args()
	clear_scene()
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
		filepath=args.kf,
		files=[{"name": os.path.basename(args.kf)}],
	)
	if not armature.animation_data or not armature.animation_data.action:
		raise RuntimeError("finished wheelchair KF did not bind to the player skeleton")
	armature.name = "WheelchairRider"
	bpy.context.scene.frame_set(0)
	bpy.context.view_layer.update()
	make_preview(armature, args.body, args.wheelchair, args.preview, SEAT_VEHICLE)
	print(f"wrote final KF preview {args.preview}")


if __name__ == "__main__":
	main()
