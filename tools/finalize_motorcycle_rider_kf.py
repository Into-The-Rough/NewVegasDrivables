import argparse
import math
import os

from pyffi.formats.nif import NifFormat
from rider_kf import strip_weapon_track


SEQUENCE = b"SpecialIdle_DrvMotorcycleRider"
ARMS_SEQUENCE = b"SpecialIdle_DrvMotorcycleArms"
NON_ACCUM = b"Bip01 NonAccum"
ROOT = b"Bip01"
CAMERA = b"Camera3rd"
IDLE_DURATION = 600.0
#pelvis height above the actor pivot, solved pelvis anchor is vehicle scene
#(11, 0, 74.2) so the pivot belongs at scene (11, 0, 0) relative to the vehicle
RIDER_ROOT_HEIGHT = 74.2
ARM_CONTROLS = {
	b"Bip01 L UpperArm",
	b"Bip01 L Forearm",
	b"Bip01 L Hand",
	b"Bip01 R UpperArm",
	b"Bip01 R Forearm",
	b"Bip01 R Hand",
}


def load_nif(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def write(data, path):
	os.makedirs(os.path.dirname(path), exist_ok=True)
	with open(path, "wb") as stream:
		data.write(stream)


def copy_link(destination, source):
	for attr in ("interpolator", "controller", "priority", "string_palette",
		"node_name_offset", "controller_type_offset"):
		if hasattr(destination, attr) and hasattr(source, attr):
			setattr(destination, attr, getattr(source, attr))
	destination.node_name = source.node_name
	destination.controller_type = source.controller_type


def clear_keys(group):
	group.num_keys = 0
	group.keys.update_size()


def set_idle_timing(sequence):
	end_key, = (key for key in sequence.text_keys.text_keys if key.value == b"end")
	sequence.start_time = 0.0
	sequence.stop_time = IDLE_DURATION
	end_key.time = sequence.stop_time


def copy_rotation(source, destination, duration):
	destination.rotation.w = source.rotation.w
	destination.rotation.x = source.rotation.x
	destination.rotation.y = source.rotation.y
	destination.rotation.z = source.rotation.z
	if source.data:
		if not destination.data:
			destination.data = NifFormat.NiTransformData()
		source_data = source.data
		destination_data = destination.data
		destination_data.rotation_type = source_data.rotation_type
		destination_data.num_rotation_keys = source_data.num_rotation_keys
		destination_data.quaternion_keys.update_size()
		source_start = source_data.quaternion_keys[0].time
		source_stop = source_data.quaternion_keys[-1].time
		source_duration = source_stop - source_start
		for source_key, key in zip(
			source_data.quaternion_keys, destination_data.quaternion_keys):
			key.time = (source_key.time - source_start) * duration / source_duration
			key.value.w = source_key.value.w
			key.value.x = source_key.value.x
			key.value.y = source_key.value.y
			key.value.z = source_key.value.z
			key.tbc.t = source_key.tbc.t
			key.tbc.b = source_key.tbc.b
			key.tbc.c = source_key.tbc.c
		clear_keys(destination_data.translations)
		clear_keys(destination_data.scales)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--raw", required=True)
	parser.add_argument("--template", required=True)
	parser.add_argument("--arms-template", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--arms-output", required=True)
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
		raise RuntimeError("raw motorcycle controls do not match the body template")

	kept = list(sequence.controlled_blocks)[1:-1]
	sequence.num_controlled_blocks = len(kept)
	sequence.controlled_blocks.update_size()
	for slot, link in zip(sequence.controlled_blocks, kept):
		copy_link(slot, link)
	sequence.name = SEQUENCE
	set_idle_timing(sequence)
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
		data.quaternion_keys[0].time = sequence.start_time
		data.quaternion_keys[1].time = sequence.stop_time
		if name == NON_ACCUM:
			#seat height rides the interpolator constant, keys on the accum root reset the idle
			clear_keys(data.translations)
			interpolator.translation.x = 0.0
			interpolator.translation.y = 0.0
			interpolator.translation.z = RIDER_ROOT_HEIGHT
		else:
			clear_keys(data.translations)
		clear_keys(data.scales)
		values = (
			interpolator.rotation.w, interpolator.rotation.x,
			interpolator.rotation.y, interpolator.rotation.z,
			interpolator.translation.x, interpolator.translation.y,
			interpolator.translation.z, interpolator.scale,
		)
		if not all(math.isfinite(value) for value in values):
			raise RuntimeError(f"raw rider control has invalid transform for {name!r}")
	write(raw, args.output)
	print(f"wrote {args.output} with {len(sequence.controlled_blocks)} controls")

	arms = load_nif(args.arms_template)
	if len(arms.roots) != 1 or not isinstance(
		arms.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("arms template must contain one NiControllerSequence")
	arms_sequence = arms.roots[0]
	body_links = {link.get_node_name(): link for link in sequence.controlled_blocks}
	arms_sequence.name = ARMS_SEQUENCE
	set_idle_timing(arms_sequence)
	for link in arms_sequence.controlled_blocks:
		name = link.get_node_name()
		if name not in ARM_CONTROLS or name not in body_links:
			raise RuntimeError(f"unexpected first-person control {name!r}")
		link.priority = 90
		copy_rotation(body_links[name].interpolator, link.interpolator, arms_sequence.stop_time)
	write(arms, args.arms_output)
	print(f"wrote {args.arms_output} with {len(arms_sequence.controlled_blocks)} controls")


if __name__ == "__main__":
	main()
