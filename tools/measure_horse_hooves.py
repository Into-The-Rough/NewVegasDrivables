"""sample the exported hoof mesh at authored KF frames; no game execution."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat

from validate_hap_rider_kf import load_nif, nearest_key, quaternion_matrix, valid

ROOT = Path(__file__).resolve().parents[1]
CREATURE = ROOT / "assets/work/hap-horse-spike/creature"
HOOVES = {
	"front_left": (b"Bip01 L Hand", b"Bip01 L Finger0"),
	"front_right": (b"Bip01 R Hand", b"Bip01 R Finger0"),
	"back_left": (b"Bip01 L Foot", b"Bip01 L Toe0"),
	"back_right": (b"Bip01 R Foot", b"Bip01 R Toe0"),
}


def pose_nodes(nodes, sequence, time):
	for link in sequence.controlled_blocks:
		#exclude planar root travel from the sole-height measurement
		if link.get_node_name() in (b"Bip01", b"Bip01 NonAccum"):
			continue
		node = nodes[link.get_node_name()]
		interpolator = link.interpolator
		keys = interpolator.data
		rotation = nearest_key(keys.quaternion_keys, time).value \
			if keys and keys.num_rotation_keys else interpolator.rotation
		if valid((rotation.w, rotation.x, rotation.y, rotation.z)):
			matrix = quaternion_matrix(rotation)
			for row in range(3):
				for column in range(3):
					setattr(node.rotation, f"m_{row + 1}{column + 1}", matrix[column][row])
		translation = nearest_key(keys.translations.keys, time).value \
			if keys and keys.translations.num_keys else interpolator.translation
		if valid(translation.as_list()):
			node.translation = translation
		if keys and keys.scales.num_keys:
			node.scale = nearest_key(keys.scales.keys, time).value
		elif valid((interpolator.scale,)):
			node.scale = interpolator.scale


def sample(path, check_skin=False):
	model = load_nif(CREATURE / "horse.nif")
	skeleton = load_nif(CREATURE / "skeleton.nif")
	sequence = load_nif(path).roots[0]
	nodes = {node.name: node for node in skeleton.get_global_iterator()
		if isinstance(node, NifFormat.NiNode)}
	shape = next(node for node in model.get_global_iterator()
		if isinstance(node, NifFormat.NiTriShape) and node.name == b"Horse Body")
	skin = shape.skin_instance
	#the body carries flat bind bones; the game resolves them against this skeleton
	for index, bone in enumerate(skin.bones):
		skin.bones[index] = nodes[bone.name]
	skin.skeleton_root = skeleton.roots[0]
	vertices = np.array([[v.x, v.y, v.z, 1] for v in shape.data.vertices])
	weights = np.zeros((len(skin.bones), len(vertices)))
	for index, bone in enumerate(skin.data.bone_list):
		for weight in bone.vertex_weights:
			weights[index, weight.index] = weight.weight
	groups = {}
	for hoof, names in HOOVES.items():
		indices = [index for index, bone in enumerate(skin.bones) if bone.name in names]
		groups[hoof] = np.flatnonzero(weights[indices].sum(axis=0) >= 0.75)
		if len(groups[hoof]) < 20:
			raise RuntimeError(f"not enough weighted hoof vertices: {hoof}")
	rows = []
	skin_error = None
	for frame in range(round((sequence.stop_time - sequence.start_time) * 30)):
		time = sequence.start_time + frame / 30
		pose_nodes(nodes, sequence, time)
		deformed = np.zeros((len(vertices), 3))
		for index, bone in enumerate(skin.bones):
			transform = skin.data.bone_list[index].get_transform() \
				* bone.get_transform(skin.skeleton_root) * skin.data.get_transform()
			deformed += (vertices @ np.array(transform.as_list()))[:, :3] * weights[index, :, None]
		if check_skin and frame == 0:
			reference, _ = shape.get_skin_deformation()
			skin_error = float(np.max(np.linalg.norm(deformed - np.array([v.as_list() for v in reference]), axis=1)))
			if skin_error > 0.001:
				raise RuntimeError(f"skinning disagrees with pyffi: {skin_error}")
		rows.append({"frame": frame, "time": time,
			"sole_z": {hoof: float(deformed[indices, 2].min()) for hoof, indices in groups.items()}})
	return {"file": str(path.relative_to(ROOT)), "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
		"duration": sequence.stop_time - sequence.start_time, "sample_hz": 30,
		"hoof_vertices": {name: len(indices) for name, indices in groups.items()},
		"pyffi_skin_error": skin_error, "samples": rows}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--output", type=Path, default=ROOT / "build/horse-hoof-timing/contacts.json")
	args = parser.parse_args()
	paths = sorted((CREATURE / "locomotion").glob("*.kf"))
	results = [sample(path, check_skin=index == 0) for index, path in enumerate(paths)]
	args.output.parent.mkdir(parents=True, exist_ok=True)
	args.output.write_text(json.dumps(results, indent=2) + "\n")
	print(f"sampled {len(results)} locomotion clips against the skinned hoof mesh")


if __name__ == "__main__":
	main()
