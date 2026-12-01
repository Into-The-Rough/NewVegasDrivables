import argparse
import math
import os

from pyffi.formats.nif import NifFormat
from rider_kf import strip_weapon_track


SEQUENCE = b"SpecialIdle_DrvWheelchairRider"
NON_ACCUM = b"Bip01 NonAccum"
ROOT = b"Bip01"
CAMERA = b"Camera3rd"
IDLE_DURATION = 2.0


def load_nif(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--raw", required=True)
	parser.add_argument("--template", required=True)
	parser.add_argument("--output", required=True)
	args = parser.parse_args()

	raw = load_nif(args.raw)
	template = load_nif(args.template)
	if len(raw.roots) != 1 or not isinstance(
		raw.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("raw rider must contain one NiControllerSequence")
	if len(template.roots) != 1 or not isinstance(
		template.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("body template must contain one NiControllerSequence")
	sequence = raw.roots[0]
	strip_weapon_track(sequence)
	strip_weapon_track(template.roots[0])
	expected = [link.get_node_name() for link in template.roots[0].controlled_blocks]
	names = [link.get_node_name() for link in sequence.controlled_blocks]
	if names != [ROOT] + expected + [CAMERA]:
		raise RuntimeError("raw wheelchair controls do not match the body template")

	sequence.num_controlled_blocks -= 1
	sequence.controlled_blocks.update_size()
	sequence.name = SEQUENCE
	sequence.start_time = 0.0
	sequence.stop_time = IDLE_DURATION
	sequence.cycle_type = NifFormat.CycleType.CYCLELOOP
	for link in sequence.controlled_blocks:
		name = link.get_node_name()
		link.priority = 0 if name == NON_ACCUM else 90
		interpolator = link.interpolator
		if not isinstance(interpolator, NifFormat.NiTransformInterpolator):
			raise RuntimeError(f"unsupported raw interpolator for {name!r}")
		data = interpolator.data
		if not data or data.num_rotation_keys != 2:
			raise RuntimeError(f"raw rider control lacks two rotation keys for {name!r}")
		for key, time in zip(data.quaternion_keys, (0.0, IDLE_DURATION)):
			key.time = time
		values = (
			interpolator.rotation.w, interpolator.rotation.x,
			interpolator.rotation.y, interpolator.rotation.z,
			interpolator.translation.x, interpolator.translation.y,
			interpolator.translation.z, interpolator.scale,
		)
		if not all(math.isfinite(value) for value in values):
			raise RuntimeError(f"raw rider control has invalid transform for {name!r}")

	os.makedirs(os.path.dirname(args.output), exist_ok=True)
	with open(args.output, "wb") as stream:
		raw.write(stream)
	print(f"wrote {args.output} with {len(sequence.controlled_blocks)} controls")


if __name__ == "__main__":
	main()
