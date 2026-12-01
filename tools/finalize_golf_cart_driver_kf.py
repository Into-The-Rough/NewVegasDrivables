import argparse
import sys
from pathlib import Path

from pyffi.formats.nif import NifFormat
from scipy.spatial.transform import Rotation

from build_bicycle_hand_grip import native_grip


SEQUENCE = b"SpecialIdle_DrvGolfCartDriver"
NON_ACCUM = b"Bip01 NonAccum"


def load(path):
	data = NifFormat.Data()
	with Path(path).open("rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def close_driver_hands(sequence):
	poses, source_hash = native_grip()
	links = {link.get_node_name().decode(): link for link in sequence.controlled_blocks}
	for name, matrix in poses.items():
		interpolator = links[name].interpolator
		if not isinstance(interpolator, NifFormat.NiTransformInterpolator) or not interpolator.data:
			raise ValueError(f"driver finger lacks transform keys: {name}")
		data = interpolator.data
		if not data.num_rotation_keys or data.rotation_type == NifFormat.KeyType.XYZROTATIONKEY:
			raise ValueError(f"driver finger lacks quaternion keys: {name}")
		rotation = Rotation.from_matrix(matrix).as_quat()
		#the source keeps every digit at bind; retain timing and wrist motion, replace only the grip
		for quaternion in [interpolator.rotation] + [key.value for key in data.quaternion_keys]:
			quaternion.x, quaternion.y, quaternion.z, quaternion.w = rotation
	return source_hash


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--raw", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--chair-template", required=True)
	parser.add_argument("--retarget-tools", required=True)
	args = parser.parse_args()
	sys.path.insert(0, args.retarget_tools)
	from finalize_fnv_kf import finalize

	report = finalize(args.skeleton, args.raw, args.output, 0, False, 1.0)
	data = load(args.output)
	if len(data.roots) != 1 or not isinstance(
		data.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("golf cart driver KF must contain one sequence")
	sequence = data.roots[0]
	if sequence.name != SEQUENCE:
		raise RuntimeError(f"unexpected sequence {sequence.name!r}")
	links = {link.get_node_name(): link for link in sequence.controlled_blocks}
	if NON_ACCUM not in links:
		raise RuntimeError("golf cart driver KF has no NonAccum control")
	chair = load(args.chair_template)
	chair_links = {link.get_node_name(): link for link in chair.roots[0].controlled_blocks}
	if NON_ACCUM not in chair_links:
		raise RuntimeError("chair template has no NonAccum control")
	non_accum = links[NON_ACCUM].interpolator
	chair_non_accum = chair_links[NON_ACCUM].interpolator
	non_accum.translation.x = chair_non_accum.translation.x
	non_accum.translation.y = chair_non_accum.translation.y
	non_accum.translation.z = chair_non_accum.translation.z
	non_accum.scale = chair_non_accum.scale
	translations = non_accum.data.translations
	translations.num_keys = 0
	translations.keys.update_size()
	report["native_grip_sha256"] = close_driver_hands(sequence)
	with Path(args.output).open("wb") as stream:
		data.write(stream)
	print(report)


if __name__ == "__main__":
	main()
