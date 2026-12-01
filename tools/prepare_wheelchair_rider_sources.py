import argparse
import hashlib
import math
from pathlib import Path

from pyffi.formats.nif import NifFormat

from extract_patrol_car import bsa_entries, extract


FILES = {
	"meshes\\characters\\_male\\lefthand.nif": (
		"vanilla_lefthand.nif",
		"61ce972cfaf2c2c9671d9077ca0c4265f9b90808538c52ce4690d45b207ddb11",
	),
	"meshes\\characters\\_male\\righthand.nif": (
		"vanilla_righthand.nif",
		"2d1a4be61ad661805ca3b6735673f20de183208194854471dac670e91a4a8bff",
	),
	"meshes\\characters\\_male\\skeleton.nif": (
		"vanilla_skeleton.nif",
		"c6667dd94fd10392f851f748438b7c69c0d2cb407448becae6431d5ed1994c4c",
	),
	"meshes\\armor\\vaultsuit\\m\\outfit.nif": (
		"vanilla_vaultsuit.nif",
		"bf8f2b4aa6f4d80f1510ee25ffeeb8cad9d87f61655d3cd721a771ee1529de4b",
	),
	"meshes\\characters\\_male\\idleanims\\dynamicidle_chairsit.kf": (
		"vanilla_dynamicidle_chairsit.kf",
		"871058bf56001a69bcc6ad770a6a018991a6674f20ccd0bb141ec4dde6cc2d4a",
	),
}
BAD_FLOAT = -3.0e38


def load_nif(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def vector_values(value):
	return value.x, value.y, value.z


def quaternion_values(value):
	return value.w, value.x, value.y, value.z


def valid(values):
	return all(math.isfinite(value) and value > BAD_FLOAT for value in values)


def set_vector(destination, values):
	destination.x, destination.y, destination.z = values


def set_quaternion(destination, values):
	destination.w, destination.x, destination.y, destination.z = values


def make_pose_template(source, output):
	data = load_nif(source)
	if len(data.roots) != 1 or not isinstance(data.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("chair idle must contain one NiControllerSequence")
	sequence = data.roots[0]
	sequence.name = b"WheelchairChairTemplate"
	sequence.start_time = 0
	sequence.stop_time = 2.0
	sequence.cycle_type = NifFormat.CycleType.CYCLELOOP
	for link in sequence.controlled_blocks:
		old = link.interpolator
		if not isinstance(old, (NifFormat.NiTransformInterpolator,
			NifFormat.NiBSplineTransformInterpolator)):
			continue
		translations = []
		rotations = []
		scales = []
		if isinstance(old, (
			NifFormat.NiBSplineTransformInterpolator,
			NifFormat.NiBSplineCompTransformInterpolator,
		)):
			translations = list(old.get_translations())
			rotations = list(old.get_rotations())
			scales = list(old.get_scales())
		else:
			transform = old.data
			if transform:
				if transform.translations.num_keys:
					translations = [vector_values(transform.translations.keys[0].value)]
				if transform.num_rotation_keys:
					rotations = [quaternion_values(transform.quaternion_keys[0].value)]
				if transform.scales.num_keys:
					scales = [transform.scales.keys[0].value]
			if not translations and valid(vector_values(old.translation)):
				translations = [vector_values(old.translation)]
			if not rotations and valid(quaternion_values(old.rotation)):
				rotations = [quaternion_values(old.rotation)]
			if not scales and math.isfinite(old.scale) and old.scale > BAD_FLOAT:
				scales = [old.scale]
		interpolator = NifFormat.NiTransformInterpolator()
		transform = NifFormat.NiTransformData()
		interpolator.data = transform
		if not translations and valid(vector_values(old.translation)):
			translations = [vector_values(old.translation)]
		if not rotations and valid(quaternion_values(old.rotation)):
			rotations = [quaternion_values(old.rotation)]
		if not scales and math.isfinite(old.scale) and old.scale > BAD_FLOAT:
			scales = [old.scale]
		if translations:
			set_vector(interpolator.translation, translations[0])
			transform.translations.interpolation = NifFormat.KeyType.LINEARKEY
			transform.translations.num_keys = 2
			transform.translations.keys.update_size()
			for key, time in zip(transform.translations.keys, (0.0, 2.0)):
				key.time = time
				set_vector(key.value, translations[0])
		if rotations:
			set_quaternion(interpolator.rotation, rotations[0])
			transform.rotation_type = NifFormat.KeyType.LINEARKEY
			transform.num_rotation_keys = 2
			transform.quaternion_keys.update_size()
			for key, time in zip(transform.quaternion_keys, (0.0, 2.0)):
				key.time = time
				set_quaternion(key.value, rotations[0])
		if scales:
			interpolator.scale = scales[0]
			transform.scales.interpolation = NifFormat.KeyType.LINEARKEY
			transform.scales.num_keys = 2
			transform.scales.keys.update_size()
			for key, time in zip(transform.scales.keys, (0.0, 2.0)):
				key.time = time
				key.value = scales[0]
		link.interpolator = interpolator
	with open(output, "wb") as stream:
		data.write(stream)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--bsa", required=True)
	parser.add_argument("--output-dir", required=True)
	args = parser.parse_args()
	output_dir = Path(args.output_dir)
	output_dir.mkdir(parents=True, exist_ok=True)
	bsa = Path(args.bsa).read_bytes()
	entries, flags = bsa_entries(bsa)
	outputs = {}
	for source, (name, expected) in FILES.items():
		blob = extract(bsa, entries, flags, source)
		digest = hashlib.sha256(blob).hexdigest()
		if digest != expected:
			raise RuntimeError(f"{source} source mismatch {len(blob)} bytes {digest}")
		output = output_dir / name
		output.write_bytes(blob)
		outputs[name] = output
		print(f"wrote {output} ({len(blob)} bytes, {digest})")
	template = output_dir / "wheelchair_chair_template.kf"
	make_pose_template(outputs["vanilla_dynamicidle_chairsit.kf"], template)
	print(f"wrote {template}")


if __name__ == "__main__":
	main()
