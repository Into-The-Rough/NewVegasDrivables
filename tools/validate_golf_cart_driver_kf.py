import argparse
import math
from pathlib import Path

from pyffi.formats.nif import NifFormat
import numpy as np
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


def quaternion_dot(left, right):
	return left.w * right.w + left.x * right.x + left.y * right.y + left.z * right.z


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--kf", required=True)
	args = parser.parse_args()
	data = load(args.kf)
	if len(data.roots) != 1 or not isinstance(
		data.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("golf cart driver KF must contain one sequence")
	sequence = data.roots[0]
	if sequence.name != SEQUENCE or sequence.cycle_type != NifFormat.CycleType.CYCLELOOP:
		raise RuntimeError("golf cart driver sequence metadata is invalid")
	if not 7.7 < sequence.stop_time - sequence.start_time < 7.8:
		raise RuntimeError(f"unexpected duration {sequence.stop_time - sequence.start_time}")
	if len(sequence.controlled_blocks) != 53:
		raise RuntimeError(f"unexpected control count {len(sequence.controlled_blocks)}")
	grip, unused = native_grip()
	checked_digits = set()
	for link in sequence.controlled_blocks:
		name = link.get_node_name()
		if link.priority != (0 if name == NON_ACCUM else 90):
			raise RuntimeError(f"invalid priority for {name!r}")
		interpolator = link.interpolator
		if not isinstance(interpolator, NifFormat.NiTransformInterpolator) or not interpolator.data:
			raise RuntimeError(f"invalid control for {name!r}")
		data_block = interpolator.data
		if data_block.translations.num_keys or data_block.scales.num_keys:
			raise RuntimeError(f"unexpected translation or scale keys for {name!r}")
		expected_keys = 0 if name == NON_ACCUM else 233
		if data_block.num_rotation_keys != expected_keys:
			raise RuntimeError(f"unexpected rotation key count for {name!r}")
		if not expected_keys:
			translation = interpolator.translation
			if abs(translation.z - 36.8496) > 0.001:
				raise RuntimeError(f"unexpected driver root height {translation.z}")
			continue
		first = data_block.quaternion_keys[0].value
		last = data_block.quaternion_keys[-1].value
		dot = min(1.0, abs(quaternion_dot(first, last)))
		angle = math.degrees(2.0 * math.acos(dot))
		if angle > 0.05:
			raise RuntimeError(f"loop endpoint mismatch for {name!r}: {angle:.3f} degrees")
		digit = name.decode()
		if digit in grip:
			for q in [interpolator.rotation] + [key.value for key in data_block.quaternion_keys]:
				values = (q.x, q.y, q.z, q.w)
				if not np.isfinite(values).all() or abs(np.linalg.norm(values) - 1) > 1e-6:
					raise RuntimeError(f"invalid finger quaternion for {name!r}")
				if not np.allclose(Rotation.from_quat(values).as_matrix(), grip[digit], atol=1e-6):
					raise RuntimeError(f"driver finger differs from native grip: {name!r}")
			checked_digits.add(digit)
	if checked_digits != set(grip):
		raise RuntimeError("driver lacks a complete two-hand grip")
	print("golf cart driver KF validation passed: 30 native grip joints throughout the loop")


if __name__ == "__main__":
	main()
