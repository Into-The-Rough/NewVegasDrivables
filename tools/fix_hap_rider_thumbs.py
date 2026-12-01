import argparse
import json
import math
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat
from scipy.spatial.transform import Rotation

from validate_hap_rider_kf import animation_pose, load_nif
from validate_rider_weapon_tracks import exact, metadata


def palm_basis(wrist, index, little):
	forward = (index + little) * 0.5 - wrist
	forward /= np.linalg.norm(forward)
	across = index - little
	across -= forward * np.dot(across, forward)
	across /= np.linalg.norm(across)
	return np.column_stack((forward, across, np.cross(forward, across)))


def fix(path, source_path, skeleton_path, relaxed=False):
	data = load_nif(path)
	sequence = data.roots[0]
	skeleton = load_nif(skeleton_path)
	source = json.loads(Path(source_path).read_text())
	links = {link.get_node_name(): link for link in sequence.controlled_blocks}
	frames = source["frames"]
	if source.get("schema") != "hap-fnv-matrix-animation-v1" or abs(source["length"] - sequence.stop_time) > 0.002:
		raise ValueError("thumb source does not match the animation")
	changed = {f"Bip01 {side} {bone}".encode() for side in ("L", "R") for bone in ("Thumb1", "Thumb11")}
	untouched = {name: exact(link, data) for name, link in links.items() if name not in changed}
	timing = metadata(sequence, data)
	class RestSequence:
		controlled_blocks = ()
	rest_pose = animation_pose(skeleton, RestSequence(), 0)
	for side in ("L", "R"):
		wrist = f"Bip01 {side} Hand".encode()
		index = f"Bip01 {side} Finger1".encode()
		little = f"Bip01 {side} Finger4".encode()
		chain = [f"Bip01 {side} {name}".encode() for name in ("Thumb1", "Thumb11", "Thumb12")]
		times = [[key.time for key in links[bone].interpolator.data.quaternion_keys] for bone in chain[:2]]
		if not times[0] or times[0] != times[1]:
			raise ValueError("thumb tracks must share their sample times")
		for key_index, key in enumerate(links[chain[0]].interpolator.data.quaternion_keys):
			frame = frames[round(key.time / source["length"] * (len(frames) - 1))]
			if sequence.cycle_type == NifFormat.CycleType.CYCLELOOP and abs(key.time - sequence.stop_time) < 0.0001:
				frame = frames[0]
			def point(name):
				p = np.array(frame[f"R_{side} {name}"], dtype=float)[:3, 3]
				p[2] *= -1
				return p
			pose = animation_pose(skeleton, sequence, key.time)
			target = palm_basis(*(np.array(pose(name)[1]) for name in (wrist, index, little)))
			origin = palm_basis(*(point(name) for name in ("Hand", "Finger1", "Finger4")))
			spread_adjustment = np.eye(3)
			if relaxed:
				first = origin.T @ (point("Finger01") - point("Finger0"))
				first /= np.linalg.norm(first)
				spread = math.atan2(first[1], first[0])
				finger_forward = []
				for finger in range(1, 5):
					a, b = (np.array(pose(f"Bip01 {side} Finger{finger}{joint}".encode())[1]) for joint in ("1", "2"))
					finger_forward.append(float(np.dot(target[:, 0], (b - a) / np.linalg.norm(b - a))))
				opening = np.clip((np.mean(finger_forward) - 0.25) / 0.5, 0, 1)
				#adduct beside the palm, not underneath it; move the whole chain to retain joint curl
				spread = min(spread, math.radians(35))
				elevation = math.asin(float(np.clip(first[2], -1, 1))) * (1 - opening)
				direction = (math.cos(elevation) * math.cos(spread),
					math.cos(elevation) * math.sin(spread), math.sin(elevation))
				spread_adjustment = Rotation.align_vectors([direction], [first])[0].as_matrix()
			for segment in range(2):
				pose = animation_pose(skeleton, sequence, key.time)
				bone, child = chain[segment:segment + 2]
				world_rotation, start = pose(bone)
				actual = np.array(pose(child)[1]) - start
				actual /= np.linalg.norm(actual)
				a, b = ("Finger0", "Finger01", "Finger02")[segment:segment + 2]
				desired = target @ spread_adjustment @ origin.T @ (point(b) - point(a))
				desired /= np.linalg.norm(desired)
				turn, _ = Rotation.align_vectors([desired], [actual])
				parent = wrist if segment == 0 else chain[0]
				if relaxed:
					#direction-only transfer retains the source's axial twist and folds the vanilla thumb web
					hand_turn = np.array(pose(wrist)[0]) @ np.array(rest_pose(wrist)[0]).T
					neutral = hand_turn @ rest_pose(bone)[0]
					axis = hand_turn @ (np.array(rest_pose(child)[1]) - rest_pose(bone)[1])
					axis /= np.linalg.norm(axis)
					turn = Rotation.align_vectors([desired], [axis])[0]
					world_rotation = neutral
				local = np.array(pose(parent)[0]).T @ turn.as_matrix() @ world_rotation
				x, y, z, w = Rotation.from_matrix(local).as_quat()
				rotation = links[bone].interpolator.data.quaternion_keys[key_index].value
				rotation.w, rotation.x, rotation.y, rotation.z = w, x, y, z
		for bone in chain[:2]:
			interpolator = links[bone].interpolator
			previous = None
			for key in interpolator.data.quaternion_keys:
				q = key.value
				values = np.array((q.w, q.x, q.y, q.z))
				if previous is not None and np.dot(previous, values) < 0:
					values *= -1
				q.w, q.x, q.y, q.z = values
				previous = values
			q = interpolator.data.quaternion_keys[0].value
			interpolator.rotation.w, interpolator.rotation.x, interpolator.rotation.y, interpolator.rotation.z = q.w, q.x, q.y, q.z
	if metadata(sequence, data) != timing or any(exact(links[name], data) != value for name, value in untouched.items()):
		raise RuntimeError("thumb fitting changed an unrelated track or sequence metadata")
	with Path(path).open("wb") as stream:
		data.write(stream)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--kf", type=Path, required=True)
	parser.add_argument("--source", type=Path, required=True)
	parser.add_argument("--skeleton", type=Path, required=True)
	parser.add_argument("--relaxed", action="store_true")
	args = parser.parse_args()
	fix(args.kf, args.source, args.skeleton, relaxed=args.relaxed)
	print(f"corrected thumb directions: {args.kf}")


if __name__ == "__main__":
	main()
