import argparse
import json
import math
import os

from pyffi.formats.nif import NifFormat
from rider_kf import strip_weapon_track


SEQUENCE = b"SpecialIdle_DrvChariotRider"
VARIANT_SUFFIX = {"": b"", "left": b"Left", "right": b"Right"}
NON_ACCUM = b"Bip01 NonAccum"
ROOT = b"Bip01"
CAMERA = b"Camera3rd"
IDLE_DURATION = 600.0
#the pogo's in-game calibration, its rider floated 24 above the pegs with the plain seat subtraction
ENGINE_BIND_OFFSET = 24.0


def load_nif(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def clear_keys(group):
	group.num_keys = 0
	group.keys.update_size()


def copy_link(destination, source):
	for attr in ("interpolator", "controller", "priority", "string_palette",
		"node_name_offset", "controller_type_offset"):
		if hasattr(destination, attr) and hasattr(source, attr):
			setattr(destination, attr, getattr(source, attr))
	destination.node_name = source.node_name
	destination.controller_type = source.controller_type


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--raw", required=True)
	parser.add_argument("--template", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--targets-report", required=True)
	parser.add_argument("--seat-height", type=float, required=True)
	parser.add_argument("--variant", default="", choices=sorted(VARIANT_SUFFIX))
	args = parser.parse_args()
	global SEQUENCE
	SEQUENCE = SEQUENCE + VARIANT_SUFFIX[args.variant]
	with open(args.targets_report, encoding="utf-8") as stream:
		pelvis_height = json.load(stream)["rider_targets"]["pelvis"][2]
	rider_root_height = pelvis_height - args.seat_height - ENGINE_BIND_OFFSET

	raw = load_nif(args.raw)
	template = load_nif(args.template)
	if len(raw.roots) != 1 or not isinstance(raw.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("raw chariot rider must contain one NiControllerSequence")
	if len(template.roots) != 1 or not isinstance(
			template.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("body template must contain one NiControllerSequence")
	sequence = raw.roots[0]
	strip_weapon_track(sequence)
	strip_weapon_track(template.roots[0])
	expected = [link.get_node_name() for link in template.roots[0].controlled_blocks]
	names = [link.get_node_name() for link in sequence.controlled_blocks]
	if names != [ROOT] + expected + [CAMERA]:
		raise RuntimeError("raw chariot controls do not match the body template")

	kept = list(sequence.controlled_blocks)[1:-1]
	sequence.num_controlled_blocks = len(kept)
	sequence.controlled_blocks.update_size()
	for slot, link in zip(sequence.controlled_blocks, kept):
		copy_link(slot, link)
	sequence.name = SEQUENCE
	sequence.start_time = 0.0
	sequence.stop_time = IDLE_DURATION
	for key in sequence.text_keys.text_keys:
		if key.value == b"end":
			key.time = IDLE_DURATION
	sequence.cycle_type = NifFormat.CycleType.CYCLELOOP
	for link in sequence.controlled_blocks:
		name = link.get_node_name()
		link.priority = 0 if name == NON_ACCUM else 90
		interpolator = link.interpolator
		if not isinstance(interpolator, NifFormat.NiTransformInterpolator):
			raise RuntimeError(f"unsupported raw interpolator for {name!r}")
		data = interpolator.data
		if not data or data.num_rotation_keys != 2:
			raise RuntimeError(f"raw chariot control lacks two rotation keys for {name!r}")
		for key, time in zip(data.quaternion_keys, (0.0, IDLE_DURATION)):
			key.time = time
		clear_keys(data.translations)
		clear_keys(data.scales)
		if name == NON_ACCUM:
			interpolator.translation.x = 0.0
			interpolator.translation.y = 0.0
			interpolator.translation.z = rider_root_height
		values = (
			interpolator.rotation.w, interpolator.rotation.x,
			interpolator.rotation.y, interpolator.rotation.z,
			interpolator.translation.x, interpolator.translation.y,
			interpolator.translation.z, interpolator.scale,
		)
		if not all(math.isfinite(value) for value in values):
			raise RuntimeError(f"raw chariot control has invalid transform for {name!r}")

	os.makedirs(os.path.dirname(args.output), exist_ok=True)
	with open(args.output, "wb") as stream:
		raw.write(stream)
	print(f"wrote {args.output} with {len(sequence.controlled_blocks)} controls")


if __name__ == "__main__":
	main()
