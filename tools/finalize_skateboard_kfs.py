import argparse
import os

from pyffi.formats.nif import NifFormat
from rider_kf import strip_weapon_track


ARM_CONTROLS = {
	b"Bip01 L UpperArm",
	b"Bip01 L Forearm",
	b"Bip01 L Hand",
	b"Bip01 R UpperArm",
	b"Bip01 R Forearm",
	b"Bip01 R Hand",
}
NON_ACCUM = b"Bip01 NonAccum"
IDLE_DURATION = 600.0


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


def links(sequence):
	return {link.get_node_name(): link for link in sequence.controlled_blocks}


def copy_rotation(source, destination):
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
		for source_key, destination_key in zip(source_data.quaternion_keys, destination_data.quaternion_keys):
			destination_key.time = (source_key.time - source_start) * IDLE_DURATION / source_duration
			destination_key.value.w = source_key.value.w
			destination_key.value.x = source_key.value.x
			destination_key.value.y = source_key.value.y
			destination_key.value.z = source_key.value.z
			destination_key.tbc.t = source_key.tbc.t
			destination_key.tbc.b = source_key.tbc.b
			destination_key.tbc.c = source_key.tbc.c
		clear_keys(destination_data.translations)
		clear_keys(destination_data.scales)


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
	if len(body.roots) != 1:
		raise RuntimeError("body template must contain one root")
	raw_sequence = next(
		(root for root in raw.roots if root.name == b"SpecialIdle_DrvSkateboardRider"),
		None,
	)
	if raw_sequence is None:
		raise RuntimeError("raw export does not contain the skateboard rider sequence")
	body_sequence = body.roots[0]
	strip_weapon_track(body_sequence)
	raw_links = links(raw_sequence)
	missing = sorted(link.get_node_name() for link in body_sequence.controlled_blocks if link.get_node_name() not in raw_links)
	if missing:
		raise RuntimeError("raw skateboard pose is missing: " + ", ".join(name.decode("ascii") for name in missing))

	body_sequence.name = b"SpecialIdle_DrvSkateboardRider"
	body_sequence.start_time = 0
	body_sequence.stop_time = IDLE_DURATION
	for link in body_sequence.controlled_blocks:
		name = link.get_node_name()
		link.priority = 0 if name == NON_ACCUM else 90
		source = raw_links[name].interpolator
		destination = link.interpolator
		copy_rotation(source, destination)
		if name == NON_ACCUM:
			destination.translation.z = 60.696
	write(body, args.body_output)

	arms = load_nif(args.arms_template)
	arms_sequence = arms.roots[0]
	body_links = links(body_sequence)
	arms_sequence.name = b"SpecialIdle_DrvSkateboardArms"
	arms_sequence.start_time = 0
	arms_sequence.stop_time = IDLE_DURATION
	for link in arms_sequence.controlled_blocks:
		name = link.get_node_name()
		if name not in ARM_CONTROLS or name not in body_links:
			raise RuntimeError(f"unexpected first-person control {name!r}")
		link.priority = 90
		copy_rotation(body_links[name].interpolator, link.interpolator)
	write(arms, args.arms_output)
	print(f"wrote {args.body_output} and {args.arms_output}")


if __name__ == "__main__":
	main()
