import argparse
import hashlib
import json
import math
import sys
from pathlib import Path

import bpy


def sample(path):
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	bpy.ops.import_scene.fbx(filepath=str(path), automatic_bone_orientation=False)
	rig = next(obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE")
	action = rig.animation_data.action
	start, stop = action.frame_range
	fps = bpy.context.scene.render.fps / bpy.context.scene.render.fps_base
	door = next(bone for bone in rig.pose.bones if bone.name.endswith("FDoor_L"))
	samples = []
	closed = None
	for frame in range(round(start), round(stop) + 1):
		bpy.context.scene.frame_set(frame)
		bpy.context.view_layer.update()
		rotation = door.matrix_basis.to_quaternion()
		if closed is None:
			closed = rotation.copy()
		angle = closed.rotation_difference(rotation).angle
		if angle > math.pi:
			angle = 2 * math.pi - angle
		samples.append(angle)
	if len(samples) != 91 or abs((stop - start) / fps - 3) > 0.0001:
		raise RuntimeError(f"unexpected source timeline {start}..{stop} at {fps} fps")
	peak = max(samples)
	if peak < math.radians(30) or samples[-1] > math.radians(0.1):
		raise RuntimeError(f"door does not open and return closed: {peak}, {samples[-1]}")
	return {"source": path.name, "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
		"bone": door.name, "fps": fps, "start_frame": start, "stop_frame": stop,
		"peak_degrees": math.degrees(peak), "angles": samples,
		"open_fractions": [value / peak for value in samples]}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--header", required=True)
	args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
	results = {direction: sample(Path(args.source) / f"AS_Car_Get{direction}_Driver_Sedan.fbx")
		for direction in ("In", "Out")}
	Path(args.output).write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8", newline="\n")
	lines = ["#pragma once", "", "//sampled from the matching entry/exit sedan FBXs, not the camera timeline",
		"namespace CarDoorSamples", "{", "\tconstexpr float kFramesPerSecond = 30.0f;"]
	for direction, result in results.items():
		lines.append(f"\tconstexpr float kGet{direction}[] = {{")
		values = result["open_fractions"]
		for start in range(0, len(values), 7):
			lines.append("\t\t" + ", ".join(f"{v:.7f}f" for v in values[start:start + 7]) + ",")
		lines.append("\t};")
	lines.extend(("}", ""))
	Path(args.header).write_text("\n".join(lines), encoding="utf-8", newline="\n")
	for direction, result in results.items():
		print(direction, result["bone"], result["peak_degrees"], "91 samples")


if __name__ == "__main__":
	main()
