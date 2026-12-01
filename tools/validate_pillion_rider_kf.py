import argparse

from pyffi.formats.nif import NifFormat

import validate_motorcycle_rider_kf as rider


SEQUENCE = b"SpecialIdle_DrvPillion"
WRIST_TARGETS = {"L": [-27.0, -9.0, 80.0], "R": [-27.0, 9.0, 80.0]}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--kf", required=True)
	parser.add_argument("--template", required=True)
	parser.add_argument("--skeleton", required=True)
	args = parser.parse_args()
	data = rider.load_nif(args.kf)
	template = rider.load_nif(args.template)
	skeleton = rider.load_nif(args.skeleton)
	if len(data.roots) != 1 or not isinstance(
			data.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("pillion KF must contain one NiControllerSequence")
	sequence = data.roots[0]
	expected = [link.get_node_name()
		for link in template.roots[0].controlled_blocks]
	rider.check_structure(sequence, SEQUENCE, 600.0, expected)
	pose = rider.animation_pose(skeleton, sequence)
	pelvis = rider.vehicle_point(pose(b"Bip01 Pelvis")[1])
	if not rider.near(pelvis, rider.PELVIS_SCENE, 1.0):
		raise RuntimeError(f"pillion pelvis moved off the saddle anchor: {pelvis!r}")
	for side in ("L", "R"):
		prefix = b"Bip01 " + side.encode("ascii")
		wrist = rider.vehicle_point(pose(prefix + b" Hand")[1])
		if not rider.near(wrist, WRIST_TARGETS[side], 2.5):
			raise RuntimeError(f"{side} pillion wrist misses the waist hold: {wrist!r}")
		ankle = rider.vehicle_point(pose(prefix + b" Foot")[1])
		if not rider.near(ankle, rider.ANKLE_TARGETS[side], 2.5):
			raise RuntimeError(f"{side} pillion ankle left the riding stance: {ankle!r}")
	left = rider.vehicle_point(pose(b"Bip01 L Hand")[1])
	right = rider.vehicle_point(pose(b"Bip01 R Hand")[1])
	if abs(left[0] - right[0]) > 1.5 or abs(left[1] + right[1]) > 1.5 \
			or abs(left[2] - right[2]) > 1.5:
		raise RuntimeError(f"pillion hands are not mirrored: L={left!r}, R={right!r}")
	print("pillion rider KF validation passed")


if __name__ == "__main__":
	main()
