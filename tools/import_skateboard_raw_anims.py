import argparse
import json
import os
import sys
from pathlib import Path

import bpy
import numpy as np

from io_scene_ueformat.importer.create.anim import create_anim
from io_scene_ueformat.importer.create.space import to_blender_space
from io_scene_ueformat.importer.dto.anim import (
	AnimDto,
	AnimMetadataDto,
	QuatKeyDto,
	TrackDto,
	VectorKeyDto,
)
from io_scene_ueformat.importer.version import EUEFormatVersion
from io_scene_ueformat.options import UEAnimOptions


def parse_args():
	args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--raw-root", required=True)
	parser.add_argument("--fbx-root", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--manifest", required=True)
	return parser.parse_args(args)


def vector(value):
	return np.array((value["X"], value["Y"], value["Z"]), dtype=np.float64)


def quaternion(value):
	return np.array((value["X"], value["Y"], value["Z"], value["W"]), dtype=np.float64)


def make_dto(document):
	properties = document["Properties"]
	frame_rate = properties["FrameRate"]
	fps = frame_rate["Numerator"] / frame_rate.get("Denominator", 1)
	number_of_keys = properties["NumberOfKeys"]
	tracks = []
	for source in properties["BoneAnimationTracks"]:
		data = source["InternalTrackData"]
		tracks.append(TrackDto(
			name=source["Name"],
			position_keys=[
				VectorKeyDto(frame=index, value=vector(value))
				for index, value in enumerate(data["PosKeys"])
			],
			rotation_keys=[
				QuatKeyDto(frame=index, value=quaternion(value))
				for index, value in enumerate(data["RotKeys"])
			],
			scale_keys=[
				VectorKeyDto(frame=index, value=vector(value))
				for index, value in enumerate(data["ScaleKeys"])
			],
		))
	dto = AnimDto(
		metadata=AnimMetadataDto(
			num_frames=number_of_keys,
			frames_per_second=fps,
		),
		tracks=tracks,
	)
	to_blender_space(dto, EUEFormatVersion.LatestVersion, 0.01)
	return dto, fps, number_of_keys


def main():
	args = parse_args()
	raw_root = Path(args.raw_root)
	fbx_root = Path(args.fbx_root)
	for path in (fbx_root, Path(args.blend).parent, Path(args.manifest).parent):
		path.mkdir(parents=True, exist_ok=True)

	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	for action in list(bpy.data.actions):
		bpy.data.actions.remove(action)

	skeleton = Path(args.skeleton)
	bpy.ops.uf.import_uemodel(
		directory=str(skeleton.parent) + os.sep,
		files=[{"name": skeleton.name}],
	)
	armatures = [obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE"]
	if len(armatures) != 1:
		raise RuntimeError(f"expected one Manny armature, found {len(armatures)}")
	armature = armatures[0]
	if len(armature.data.bones) != 164:
		raise RuntimeError(f"expected the 164-bone Manny skeleton, found {len(armature.data.bones)} bones")

	entries = []
	sources = sorted(raw_root.rglob("*.anim.json"))
	for index, source in enumerate(sources, 1):
		document = json.loads(source.read_text(encoding="utf-8"))
		dto, fps, number_of_keys = make_dto(document)
		name = source.name.removesuffix(".anim.json")
		action = create_anim(
			dto,
			UEAnimOptions(
				link=True,
				scale_factor=0.01,
				rotation_only=False,
				import_curves=False,
				override_skeleton=armature,
			),
			name,
		)
		action.use_frame_range = True
		action.frame_start = 0
		action.frame_end = number_of_keys - 1
		action["source_raw_animation"] = str(source)
		action["source_fps"] = fps

		scene = bpy.context.scene
		scene.frame_start = 0
		scene.frame_end = number_of_keys - 1
		scene.render.fps = round(fps)
		scene.render.fps_base = round(fps) / fps
		scene.frame_set(0)
		bpy.context.view_layer.update()
		bpy.ops.object.select_all(action="DESELECT")
		armature.select_set(True)
		bpy.context.view_layer.objects.active = armature

		relative = source.relative_to(raw_root)
		output = (fbx_root / relative).with_suffix("").with_suffix(".FBX")
		output.parent.mkdir(parents=True, exist_ok=True)
		result = bpy.ops.export_scene.fbx(
			filepath=str(output),
			use_selection=True,
			object_types={"ARMATURE"},
			add_leaf_bones=False,
			use_armature_deform_only=False,
			bake_anim=True,
			bake_anim_use_all_bones=True,
			bake_anim_use_nla_strips=False,
			bake_anim_use_all_actions=False,
			bake_anim_force_startend_keying=False,
			bake_anim_step=1.0,
			bake_anim_simplify_factor=0.0,
		)
		if "FINISHED" not in result:
			raise RuntimeError(f"FBX export failed: {source}")
		entries.append({
			"name": name,
			"source": str(source),
			"fbx": str(output),
			"frames": number_of_keys,
			"fps": fps,
			"tracks": len(dto.tracks),
		})
		if index % 10 == 0 or index == len(sources):
			print(f"exported {index}/{len(sources)} Manny FBXs")

	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	Path(args.manifest).write_text(json.dumps({
		"schema": "skateboard-raw-manny-import-v1",
		"skeleton": str(skeleton),
		"animations": len(entries),
		"entries": entries,
	}, indent=2), encoding="utf-8")


if __name__ == "__main__":
	main()
