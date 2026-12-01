"""sample a Malbers rider FBX take straight from Blender into the matrix JSON the
rider retarget reads, the same schema the Unity exporter writes. runs inside
blender: blender -b --python export_hap_rider_clip.py -- --model ... --animation ...

unity expresses the fbx in its own y-up left-handed world. fitted against unity
exports of the neigh, turn and jump clips, unity = P @ blender with P mapping
x to -x, z to y and y to -z, a reflection. blender's importer also hands each
node a different local frame, a constant per bone, so the frames are corrected
with the per-bone matrix measured from the idle pair under the same P, and the
rest pose is taken from the unity export, which keeps every bone's offset from
rest identical for the retarget. the idle alone cannot validate P, it barely
moves and the per-bone correction absorbs a wrong axis"""
import argparse
import json
import sys

import bpy
from mathutils import Matrix

P = Matrix(((-1.0, 0.0, 0.0, 0.0), (0.0, 0.0, 1.0, 0.0), (0.0, -1.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0)))


def rigid(matrix):
	return Matrix.LocRotScale(matrix.translation, matrix.to_quaternion().normalized(), (1.0, 1.0, 1.0))


def unity(matrix, correction=None):
	converted = P @ rigid(matrix)
	if correction is not None:
		converted = converted @ correction
	return [list(row) for row in converted]


def clear_scene():
	for obj in list(bpy.data.objects):
		bpy.data.objects.remove(obj, do_unlink=True)
	for action in list(bpy.data.actions):
		bpy.data.actions.remove(action)


def import_fbx(path):
	before = set(bpy.context.scene.objects)
	bpy.ops.import_scene.fbx(filepath=path, automatic_bone_orientation=False)
	return [obj for obj in bpy.context.scene.objects if obj not in before]


def rider_bones(names):
	return [name for name in names if name.startswith("R_") and name != "R_Footsteps"]


def main():
	argv = sys.argv[sys.argv.index("--") + 1:]
	parser = argparse.ArgumentParser()
	parser.add_argument("--animation", required=True)
	parser.add_argument("--clip", required=True)
	parser.add_argument("--first", type=int, required=True)
	parser.add_argument("--last", type=int, required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--rest-json", required=True, help="a unity export whose rest pose is reused")
	parser.add_argument("--frame-correction", required=True, help="per bone 3x3 from the idle pair")
	args = parser.parse_args(argv)

	with open(args.rest_json, encoding="utf-8") as stream:
		rest = json.load(stream)["rest"]
	with open(args.frame_correction, encoding="utf-8") as stream:
		correction = {name: Matrix(rows).to_4x4() for name, rows in json.load(stream).items()}
	names = rider_bones(rest.keys())
	if len(names) != 53:
		raise RuntimeError(f"expected 53 rider bones in the rest, found {len(names)}")

	clear_scene()
	nodes = {obj.name: obj for obj in import_fbx(args.animation) if obj.type == "EMPTY"}
	missing = [name for name in names if name not in nodes]
	if missing:
		raise RuntimeError(f"animation lacks bones: {missing}")
	take_start = min(int(action.frame_range[0]) for action in bpy.data.actions)
	take_end = max(int(action.frame_range[1]) for action in bpy.data.actions)
	if args.first < 0 or take_start + args.last > take_end:
		raise RuntimeError(f"clip {args.first}..{args.last} outside take {take_start}..{take_end}")
	fps = 30.0
	frames = []
	for frame in range(args.first, args.last + 1):
		bpy.context.scene.frame_set(take_start + frame)
		bpy.context.view_layer.update()
		frames.append({name: unity(nodes[name].matrix_world, correction[name]) for name in names})
	data = {
		"schema": "hap-fnv-matrix-animation-v1",
		"action": args.clip,
		"source": args.animation,
		"fps": fps,
		"length": (len(frames) - 1) / fps,
		"rest": rest,
		"frames": frames,
	}
	with open(args.output, "w", encoding="utf-8") as stream:
		json.dump(data, stream, separators=(",", ":"))
	print(f"wrote {args.output}: {len(frames)} frames")


if __name__ == "__main__":
	main()
