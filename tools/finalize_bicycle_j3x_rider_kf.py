import argparse
import math
import os

from pyffi.formats.nif import NifFormat
from rider_kf import strip_weapon_track


SEQUENCE = b"SpecialIdle_DrvBicycleRider"
ARMS_SEQUENCE = b"SpecialIdle_DrvBicycleHandlebars"
NON_ACCUM = b"Bip01 NonAccum"
ROOT = b"Bip01"
CAMERA = b"Camera3rd"
IDLE_DURATION = 2.0
ARMS_DURATION = 600.0
NONACCUM_HEIGHT = 80.0	#pelvis at bicycle model z 72, runtime anchor z -8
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


def links(sequence):
	return {link.get_node_name(): link for link in sequence.controlled_blocks}


def clear_keys(group):
	group.num_keys = 0
	group.keys.update_size()


def copy_rotation(source, destination, duration):
	destination.rotation.w = source.rotation.w
	destination.rotation.x = source.rotation.x
	destination.rotation.y = source.rotation.y
	destination.rotation.z = source.rotation.z
	if not source.data or not source.data.num_rotation_keys:
		raise RuntimeError("raw control lacks rotation keys")
	if not destination.data:
		destination.data = NifFormat.NiTransformData()
	source_data = source.data
	destination_data = destination.data
	destination_data.rotation_type = source_data.rotation_type
	destination_data.num_rotation_keys = source_data.num_rotation_keys
	destination_data.quaternion_keys.update_size()
	source_start = source_data.quaternion_keys[0].time
	source_stop = source_data.quaternion_keys[-1].time
	source_duration = max(source_stop - source_start, 0.0001)
	for source_key, destination_key in zip(
		source_data.quaternion_keys, destination_data.quaternion_keys):
		destination_key.time = (source_key.time - source_start) * duration / source_duration
		destination_key.value.w = source_key.value.w
		destination_key.value.x = source_key.value.x
		destination_key.value.y = source_key.value.y
		destination_key.value.z = source_key.value.z
		values = (destination_key.value.w, destination_key.value.x,
			destination_key.value.y, destination_key.value.z)
		if not all(math.isfinite(value) for value in values):
			raise RuntimeError("non-finite rotation key")
	clear_keys(destination_data.translations)
	clear_keys(destination_data.scales)


def set_times(sequence, duration):
	sequence.start_time = 0.0
	sequence.stop_time = duration
	sequence.cycle_type = NifFormat.CycleType.CYCLELOOP
	tk = sequence.text_keys
	if tk and tk.num_text_keys >= 2:
		tk.text_keys[0].time = 0.0
		tk.text_keys[0].value = b"start"
		tk.text_keys[-1].time = duration
		tk.text_keys[-1].value = b"end"


def write(data, path):
	os.makedirs(os.path.dirname(path), exist_ok=True)
	with open(path, "wb") as stream:
		data.write(stream)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--raw", required=True)
	parser.add_argument("--body-template", required=True)
	parser.add_argument("--arms-template", required=True)
	parser.add_argument("--body-output", required=True)
	parser.add_argument("--arms-output", required=True)
	args = parser.parse_args()

	raw = load_nif(args.raw)
	body = load_nif(args.body_template)
	if len(raw.roots) != 1 or not isinstance(raw.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("raw rider must contain one NiControllerSequence")
	if len(body.roots) != 1 or not isinstance(body.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("body template must contain one NiControllerSequence")
	raw_sequence = raw.roots[0]
	body_sequence = body.roots[0]
	strip_weapon_track(raw_sequence)
	strip_weapon_track(body_sequence)
	expected = [link.get_node_name() for link in body_sequence.controlled_blocks]
	names = [link.get_node_name() for link in raw_sequence.controlled_blocks]
	if names != [ROOT] + expected + [CAMERA]:
		raise RuntimeError("raw bicycle controls do not match the body template")
	raw_links = links(raw_sequence)

	body_sequence.name = SEQUENCE
	#a special idle ends with its sequence, the proven riders hold for 600s
	set_times(body_sequence, 600.0)
	for link in body_sequence.controlled_blocks:
		name = link.get_node_name()
		link.priority = 0 if name == NON_ACCUM else 90
		copy_rotation(raw_links[name].interpolator, link.interpolator, IDLE_DURATION)
		if name == NON_ACCUM:
			#template statics keep the vanilla bind locals, only the seat height is dictated
			interpolator = link.interpolator
			interpolator.translation.x = 0.0
			interpolator.translation.y = 0.0
			interpolator.translation.z = NONACCUM_HEIGHT
			interpolator.scale = 1.0
			#seat height rides the interpolator constant, keys on the accum root reset the idle
			clear_keys(interpolator.data.translations)
	write(body, args.body_output)

	arms = load_nif(args.arms_template)
	arms_sequence = arms.roots[0]
	arms_names = {link.get_node_name() for link in arms_sequence.controlled_blocks}
	if arms_names != ARM_CONTROLS:
		raise RuntimeError("arms template does not carry the six arm controls")
	arms_sequence.name = ARMS_SEQUENCE
	set_times(arms_sequence, ARMS_DURATION)
	for link in arms_sequence.controlled_blocks:
		link.priority = 90
		copy_rotation(raw_links[link.get_node_name()].interpolator,
			link.interpolator, ARMS_DURATION)
	write(arms, args.arms_output)
	print(f"wrote {args.body_output} ({len(body_sequence.controlled_blocks)} controls) "
		f"and {args.arms_output} ({len(arms_sequence.controlled_blocks)} controls)")


if __name__ == "__main__":
	main()
