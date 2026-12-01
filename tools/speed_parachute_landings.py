import argparse
import shutil
from pathlib import Path

from pyffi.formats.nif import NifFormat


ROOT = Path(__file__).resolve().parents[1]
MOD_ROOT = ROOT / "mod/meshes/characters/_male/idleanims/drivables/chute"
DEPLOY_ROOT = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables/meshes/characters/_male/idleanims/drivables/chute")
FILES = ("JumpLand", "JumpLandForward", "JumpLandBackward", "JumpLandLeft", "JumpLandRight")

#target lengths in seconds, source clips run 1.3 to 2.6 s against vanilla's 0.73
TARGETS = {
	"land1": 1.0,
	"land2": 1.1,
	"land3": 1.3,
	"crash1": 1.1,
	"crash2": 1.45,
	"crash3": 1.5,
}
FRAME = 1.0 / 30.0


def _scale_keys(keys, factor):
	for key in keys:
		key.time *= factor


def retime(path, target):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	sequence = next(b for b in data.roots if isinstance(b, NifFormat.NiControllerSequence))
	current = sequence.stop_time - sequence.start_time
	factor = target / current
	if abs(factor - 1.0) > 1e-4:
		for link in sequence.controlled_blocks:
			interp = link.interpolator
			block = getattr(interp, "data", None)
			if block is None:
				continue
			_scale_keys(block.quaternion_keys, factor)
			for axis in block.xyz_rotations:
				_scale_keys(axis.keys, factor)
			_scale_keys(block.translations.keys, factor)
			_scale_keys(block.scales.keys, factor)
		sequence.stop_time = sequence.start_time + target
	text = sequence.text_keys
	text.num_text_keys = 4
	text.text_keys.update_size()
	for key, (time, value) in zip(text.text_keys, (
		(sequence.start_time, b"start"),
		(sequence.start_time + FRAME, b"Blend:3"),
		(sequence.stop_time - FRAME, b"BlendOut: 8"),
		(sequence.stop_time, b"end"),
	)):
		key.time = time
		key.value = value
	with path.open("wb") as stream:
		data.write(stream)
	return current, sequence.stop_time - sequence.start_time


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--no-deploy", action="store_true")
	args = parser.parse_args()
	for folder, target in TARGETS.items():
		for name in FILES:
			path = MOD_ROOT / folder / f"{name}.kf"
			before, after = retime(path, target)
			print(f"{folder}/{name}: {before:.3f} -> {after:.3f}")
			if not args.no_deploy:
				deployed = DEPLOY_ROOT / folder / path.name
				deployed.parent.mkdir(parents=True, exist_ok=True)
				shutil.copy2(path, deployed)


if __name__ == "__main__":
	main()
