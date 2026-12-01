import argparse
import math
from pathlib import Path

from pyffi.formats.nif import NifFormat


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_CREATURE_ROOT = ROOT / "assets/work/hap-horse-spike/creature"
ROTATION_TOLERANCE_DEGREES = 0.1
VALUE_TOLERANCE = 0.001
DISTANCE_TOLERANCE = 0.05
ROOT_MOTION_CLIPS = {
	Path("locomotion/mtforward.kf"): 98.0,
	Path("locomotion/mtfastforward.kf"): 173.4148,
	Path("locomotion/mtbackward.kf"): -98.0,
}
KNOWN_IN_PLACE_CLIPS = {
	Path("mtidle.kf"),
	Path("locomotion/mtleft.kf"),
	Path("locomotion/mtright.kf"),
	Path("locomotion/mtfastleft.kf"),
	Path("locomotion/mtfastright.kf"),
	Path("locomotion/mtfastbackward.kf"),
	Path("locomotion/mtdodgeleft.kf"),
	Path("locomotion/mtdodgeright.kf"),
	Path("locomotion/mtdodgeforward.kf"),
	Path("locomotion/mtjumploopleft.kf"),
	Path("locomotion/mtjumploopright.kf"),
	Path("actions/jump_canter.kf"),
	Path("actions/turn_left.kf"),
	Path("actions/turn_right.kf"),
	Path("mtjumpstart.kf"),
	Path("actions/neigh.kf"),
	Path("mtturnleft.kf"),
	Path("mtturnright.kf"),
	Path("death.kf"),
	Path("mtdeath.kf"),
	Path("h2hdeath.kf"),
	Path("recoil.kf"),
	Path("h2hrecoil.kf"),
}


IDENTITY_ROTATION = (
	(1.0, 0.0, 0.0),
	(0.0, 1.0, 0.0),
	(0.0, 0.0, 1.0),
)
#legacy imported basis, now baked into Spine0 instead of NonAccum
WRAPPER_ROTATION = (
	(0.0, 1.0, 0.0),
	(-1.0, 0.0, 0.0),
	(0.0, 0.0, 1.0),
)


class ValidationError(RuntimeError):
	pass


def read_nif(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def close(actual, expected, tolerance=VALUE_TOLERANCE):
	return math.isfinite(actual) and abs(actual - expected) <= tolerance


def matrix_values(matrix):
	return (
		(matrix.m_11, matrix.m_12, matrix.m_13),
		(matrix.m_21, matrix.m_22, matrix.m_23),
		(matrix.m_31, matrix.m_32, matrix.m_33),
	)


def quaternion_matrix(rotation):
	values = (rotation.w, rotation.x, rotation.y, rotation.z)
	if not all(math.isfinite(value) for value in values):
		raise ValidationError("Bip01 has a non-finite rotation")
	w, x, y, z = values
	length = math.sqrt(w * w + x * x + y * y + z * z)
	if length <= 1e-8:
		raise ValidationError("Bip01 has a zero-length rotation")
	w, x, y, z = (value / length for value in values)
	return (
		(1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y + w * z),
			2.0 * (x * z - w * y)),
		(2.0 * (x * y - w * z), 1.0 - 2.0 * (x * x + z * z),
			2.0 * (y * z + w * x)),
		(2.0 * (x * z + w * y), 2.0 * (y * z - w * x),
			1.0 - 2.0 * (x * x + y * y)),
	)


def rotation_difference_degrees(left, right):
	relative_trace = sum(
		sum(left[row][column] * right[row][column] for column in range(3))
		for row in range(3)
	)
	cosine = max(-1.0, min(1.0, (relative_trace - 1.0) * 0.5))
	return math.degrees(math.acos(cosine))


def controlled_blocks(sequence, label):
	blocks = {}
	for block in sequence.controlled_blocks:
		if block.node_name in blocks:
			raise ValidationError(
				f"{label}: duplicate control for {block.node_name!r}")
		blocks[block.node_name] = block
	return blocks


def transform_interpolator(block, node_name, label):
	if block.controller_type != b"NiTransformController" \
			or not isinstance(block.interpolator, NifFormat.NiTransformInterpolator):
		raise ValidationError(f"{label}: {node_name.decode()} is not a transform control")
	return block.interpolator


def validate_non_accum(block, label, wrapper_rotation):
	interpolator = transform_interpolator(block, b"Bip01 NonAccum", label)
	translation = interpolator.translation
	if not all(close(value, 0.0) for value in
			(translation.x, translation.y, translation.z)):
		raise ValidationError(f"{label}: Bip01 NonAccum has base translation")
	wrapper_error = rotation_difference_degrees(
		quaternion_matrix(interpolator.rotation), wrapper_rotation)
	if wrapper_error > ROTATION_TOLERANCE_DEGREES:
		raise ValidationError(
			f"{label}: Bip01 NonAccum differs from the skeleton wrapper by "
			f"{wrapper_error:.3f} degrees")
	if not close(interpolator.scale, 1.0):
		raise ValidationError(f"{label}: Bip01 NonAccum has non-unit scale")
	data = interpolator.data
	if not isinstance(data, NifFormat.NiTransformData):
		raise ValidationError(f"{label}: Bip01 NonAccum has no transform data")
	if data.num_rotation_keys != 0 or data.translations.num_keys != 0 \
			or data.scales.num_keys != 0:
		raise ValidationError(f"{label}: Bip01 NonAccum contains animation keys")


def validate_bip_rotation(interpolator, skeleton_rotation, label):
	error = rotation_difference_degrees(
		quaternion_matrix(interpolator.rotation), skeleton_rotation)
	if error > ROTATION_TOLERANCE_DEGREES:
		raise ValidationError(
			f"{label}: Bip01 differs from skeleton bind by {error:.3f} degrees")
	data = interpolator.data
	if not isinstance(data, NifFormat.NiTransformData):
		raise ValidationError(f"{label}: Bip01 has no transform data")
	if data.num_rotation_keys != 0:
		raise ValidationError(f"{label}: Bip01 contains rotation keys")
	return data, error


def validate_root_motion(data, expected_distance, label):
	translations = data.translations
	if translations.num_keys < 2:
		raise ValidationError(f"{label}: Bip01 has no root-motion curve")
	keys = list(translations.keys)
	first = keys[0].value
	if not all(close(value, 0.0) for value in (first.x, first.y, first.z)):
		raise ValidationError(f"{label}: root motion does not begin at the origin")
	direction = 1.0 if expected_distance > 0.0 else -1.0
	previous = 0.0
	previous_time = -math.inf
	for key in keys:
		value = key.value
		if not all(math.isfinite(component) for component in
				(key.time, value.x, value.y, value.z)):
			raise ValidationError(f"{label}: root motion contains a non-finite key")
		if key.time < previous_time:
			raise ValidationError(f"{label}: root-motion keys are out of order")
		if not close(value.x, 0.0) or not close(value.z, 0.0):
			raise ValidationError(
				f"{label}: root motion leaves the Y axis at {key.time:.6f}s")
		if direction * value.y < -VALUE_TOLERANCE:
			raise ValidationError(
				f"{label}: root motion travels in the wrong signed Y direction")
		if direction * (value.y - previous) < -VALUE_TOLERANCE:
			raise ValidationError(f"{label}: root motion reverses direction")
		previous = value.y
		previous_time = key.time
	last = keys[-1].value
	if not close(last.y, expected_distance, DISTANCE_TOLERANCE):
		raise ValidationError(
			f"{label}: expected {expected_distance:+.4f} Y, got {last.y:+.4f}")


def validate_clip_data(data, relative_path, expected_distance, skeleton_rotation,
		label=None, wrapper_rotation=None):
	label = label or relative_path.as_posix()
	if len(data.roots) != 1 or not isinstance(
			data.roots[0], NifFormat.NiControllerSequence):
		raise ValidationError(f"{label}: not a controller-sequence KF")
	blocks = controlled_blocks(data.roots[0], label)
	non_accum = blocks.get(b"Bip01 NonAccum")
	if non_accum is None:
		raise ValidationError(f"{label}: missing Bip01 NonAccum control")
	validate_non_accum(non_accum, label,
		wrapper_rotation if wrapper_rotation is not None else IDENTITY_ROTATION)
	bip = blocks.get(b"Bip01")
	if expected_distance is None:
		if bip is not None:
			raise ValidationError(f"{label}: in-place clip controls Bip01")
		return None
	if bip is None:
		raise ValidationError(f"{label}: translated clip has no Bip01 control")
	interpolator = transform_interpolator(bip, b"Bip01", label)
	translation = interpolator.translation
	if not all(close(value, 0.0) for value in
			(translation.x, translation.y, translation.z)):
		raise ValidationError(f"{label}: Bip01 has base translation")
	if not close(interpolator.scale, 1.0):
		raise ValidationError(f"{label}: Bip01 has non-unit scale")
	transform_data, rotation_error = validate_bip_rotation(
		interpolator, skeleton_rotation, label)
	if transform_data.scales.num_keys != 0:
		raise ValidationError(f"{label}: Bip01 contains scale keys")
	validate_root_motion(transform_data, expected_distance, label)
	return rotation_error


def skeleton_node_rotation(path, name):
	data = read_nif(path)
	if len(data.roots) != 1:
		raise ValidationError(f"{path}: skeleton has the wrong root count")
	nodes = [block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiNode) and block.name == name]
	if len(nodes) != 1:
		raise ValidationError(f"{path}: skeleton has {len(nodes)} {name.decode()} nodes")
	return matrix_values(nodes[0].rotation)


def skeleton_bind_rotation(path):
	rotation = skeleton_node_rotation(path, b"Bip01")
	if rotation_difference_degrees(rotation, IDENTITY_ROTATION) > ROTATION_TOLERANCE_DEGREES:
		raise ValidationError(f"{path}: Bip01 bind is not identity")
	return rotation


def skeleton_wrapper_rotation(path):
	rotation = skeleton_node_rotation(path, b"Bip01 NonAccum")
	if rotation_difference_degrees(rotation, IDENTITY_ROTATION) > ROTATION_TOLERANCE_DEGREES:
		raise ValidationError(f"{path}: Bip01 NonAccum bind is not identity")
	return rotation


def run_negative_fixture(forward_path, skeleton_rotation, wrapper_rotation=None):
	#restoring the old wrapper double-rotates the baked root
	data = read_nif(forward_path)
	blocks = controlled_blocks(data.roots[0], "rotated NonAccum fixture")
	interpolator = transform_interpolator(
		blocks[b"Bip01 NonAccum"], b"Bip01 NonAccum", "rotated NonAccum fixture")
	interpolator.rotation.w = math.sqrt(0.5)
	interpolator.rotation.x = 0.0
	interpolator.rotation.y = 0.0
	interpolator.rotation.z = math.sqrt(0.5)
	try:
		validate_clip_data(data, Path("rotated-fixture.kf"), 98.0,
			skeleton_rotation, "rotated NonAccum fixture", wrapper_rotation)
	except ValidationError as error:
		message = str(error)
		if "90.000 degrees" not in message:
			raise ValidationError(
				f"negative fixture failed for the wrong reason: {message}") from error
		return message
	raise ValidationError("rotated NonAccum negative fixture was accepted")


def main():
	parser = argparse.ArgumentParser(
		description="validate final HAP creature root orientation and motion")
	parser.add_argument("--creature-root", type=Path, default=DEFAULT_CREATURE_ROOT)
	args = parser.parse_args()
	creature_root = args.creature_root.resolve()
	skeleton_path = creature_root / "skeleton.nif"
	if not skeleton_path.is_file():
		raise FileNotFoundError(skeleton_path)
	skeleton_rotation = skeleton_bind_rotation(skeleton_path)
	wrapper_rotation = skeleton_wrapper_rotation(skeleton_path)
	required = set(ROOT_MOTION_CLIPS) | KNOWN_IN_PLACE_CLIPS
	missing = sorted(path.as_posix() for path in required
		if not (creature_root / path).is_file())
	if missing:
		raise ValidationError(f"missing final horse KFs: {', '.join(missing)}")
	fixture_result = run_negative_fixture(
		creature_root / Path("locomotion/mtforward.kf"), skeleton_rotation,
		wrapper_rotation)
	print(f"ok negative fixture: rejected rotated NonAccum: {fixture_result}")
	all_clips = sorted(
		(path.relative_to(creature_root) for path in creature_root.rglob("*.kf")),
		key=lambda path: path.as_posix())
	for relative_path in all_clips:
		if relative_path == Path("actions/SpecialIdle_DrvHorse_Crap.kf"):
			partial = read_nif(creature_root / relative_path).roots[0]
			if {block.node_name for block in partial.controlled_blocks} != {
					f"Bip01 Tail{index:02}".encode() for index in range(1, 6)}:
				raise ValidationError("tail overlay controls the horse root")
			continue
		expected_distance = ROOT_MOTION_CLIPS.get(relative_path)
		if relative_path not in ROOT_MOTION_CLIPS:
			expected_distance = None
		rotation_error = validate_clip_data(
			read_nif(creature_root / relative_path), relative_path,
			expected_distance, skeleton_rotation, wrapper_rotation=wrapper_rotation)
		if expected_distance is None:
			print(f"ok in-place {relative_path.as_posix()}: no Bip01 control")
		else:
			print(
				f"ok root {relative_path.as_posix()}: {expected_distance:+.4f} Y, "
				f"bind error {rotation_error:.6f} degrees")
	print(f"orientation validation passed: {len(all_clips)} final KFs")


if __name__ == "__main__":
	main()
