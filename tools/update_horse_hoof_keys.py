"""update only the fast-gait sound notes, retaining the shipped poses and blends."""
import argparse
from pathlib import Path
import shutil

from build_hap_horse_creature_test import ANIMATION_TEXT_KEYS, FAST_HOOF_FRAMES, read_nif, write_nif
from validate_rider_weapon_tracks import exact

ROOT = Path(__file__).resolve().parents[1]
CREATURE = ROOT / "mod/meshes/drivables/HAP_Horse"


def is_hoof(value):
	return value.startswith(b"Sound:") and value.endswith(b"HorseFootstep")


def without_text(sequence, data):
	return tuple((field.name, exact(getattr(sequence, field.name), data))
		for field in sequence._get_filtered_attribute_list(data)
		if field.name != "text_keys")


def validate(path, name, before=None):
	data = read_nif(path)
	sequence = data.roots[0]
	if (data.version, data.user_version, data.user_version_2) != (0x14020007, 11, 34):
		raise RuntimeError(f"{path}: incorrect KF version")
	keys = [(key.time, key.value) for key in sequence.text_keys.text_keys]
	actual = [key for key in keys if key[1].startswith((b"Sound:", b"Enum:"))]
	expected = ANIMATION_TEXT_KEYS[name]
	if len(actual) != len(expected) or any(value != sound or abs(time - when) > 1e-6
			for (time, value), (when, sound) in zip(actual, expected)):
		raise RuntimeError(f"{path}: incorrect hoof sounds")
	if keys[0][1] != b"start" or any(not sequence.start_time < time < sequence.stop_time
			for time, _ in actual):
		raise RuntimeError(f"{path}: sound notes outside the native playback interval")
	if before:
		old = read_nif(before)
		previous = old.roots[0]
		if without_text(sequence, data) != without_text(previous, old):
			raise RuntimeError(f"{path}: sequence or pose changed")
		retained = [(key.time, key.value) for key in previous.text_keys.text_keys
			if not is_hoof(key.value)]
		if [key for key in keys if not is_hoof(key[1])] != retained:
			raise RuntimeError(f"{path}: non-hoof text keys changed")
	return sequence, actual


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--write", action="store_true")
	parser.add_argument("--before-root", type=Path)
	args = parser.parse_args()
	if args.write and not args.before_root:
		parser.error("--write requires --before-root for preservation checks")
	for name in FAST_HOOF_FRAMES:
		path = CREATURE / name
		before = args.before_root / name if args.before_root else None
		if args.write:
			before.parent.mkdir(parents=True, exist_ok=True)
			if before.exists():
				raise FileExistsError(before)
			shutil.copy2(path, before)
			data = read_nif(path)
			sequence = data.roots[0]
			keys = [(key.time, key.value) for key in sequence.text_keys.text_keys
				if not is_hoof(key.value)]
			keys = sorted([*keys, *ANIMATION_TEXT_KEYS[name]], key=lambda key: key[0])
			sequence.text_keys.num_text_keys = len(keys)
			sequence.text_keys.text_keys.update_size()
			for key, (time, value) in zip(sequence.text_keys.text_keys, keys):
				key.time, key.value = time, value
			write_nif(data, path)
		sequence, sounds = validate(path, name, before)
		print(f"{name}: {len(sounds)} native contacts, {sequence.num_controlled_blocks} controls")


if __name__ == "__main__":
	main()
