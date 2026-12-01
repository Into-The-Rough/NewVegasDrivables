#!/usr/bin/env python3

import hashlib
import json
import wave
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "docs/audio/tyre_runtime_manifest.json"
PUNCTURE_MANIFEST = ROOT / "docs/audio/tyre_puncture_runtime_manifest.json"
MOD = ROOT / "mod"
SOURCE = ROOT / "Drivables.cpp"
CONFIG = ROOT / "config/NewVegasDrivables.ini"
DEFAULTS = ROOT / "drivables/Config.h"


def sha256(path):
	digest = hashlib.sha256()
	with path.open("rb") as stream:
		for block in iter(lambda: stream.read(1024 * 1024), b""):
			digest.update(block)
	return digest.hexdigest()


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	files = manifest.get("files", [])
	if len(files) != 40:
		raise RuntimeError(f"tyre manifest expected 40 files, found {len(files)}")
	seen = set()
	source = SOURCE.read_text(encoding="utf-8")
	source_lower = source.lower()
	for entry in files:
		key = (entry["bank"], entry["role"])
		if key in seen:
			raise RuntimeError(f"duplicate tyre manifest route {key}")
		seen.add(key)
		path = MOD / Path(entry["runtime"].replace("\\", "/"))
		if not path.is_file():
			raise FileNotFoundError(path)
		if sha256(path) != entry["sha256"]:
			raise RuntimeError(f"tyre runtime hash changed: {path}")
		with wave.open(str(path), "rb") as audio:
			shape = (audio.getnchannels(), audio.getframerate(), audio.getsampwidth(), audio.getcomptype())
		if shape != (1, 44100, 2, "NONE"):
			raise RuntimeError(f"unexpected tyre WAV shape {shape}: {path}")
		runtime_path = "Data\\" + entry["runtime"]
		cpp_literal = runtime_path.replace("\\", "\\\\")
		if f'"{cpp_literal}"'.lower() not in source_lower:
			raise RuntimeError(f"tyre runtime file is not routed by Drivables.cpp: {runtime_path}")
	for path in (SOURCE, CONFIG, DEFAULTS):
		if "roll_metal.wav" in path.read_text(encoding="utf-8"):
			raise RuntimeError(f"retired roll_metal.wav remains routed by {path.name}")
	if "sSndDoorTear=none" not in CONFIG.read_text(encoding="utf-8"):
		raise RuntimeError("door tear placeholder is not disabled")

	puncture_manifest = json.loads(PUNCTURE_MANIFEST.read_text(encoding="utf-8"))
	punctures = puncture_manifest.get("files", [])
	if len(punctures) != 4:
		raise RuntimeError(f"tyre puncture manifest expected 4 files, found {len(punctures)}")
	seen = set()
	for entry in punctures:
		path = MOD / Path(entry["runtime"].replace("\\", "/"))
		if path.name in seen:
			raise RuntimeError(f"duplicate tyre puncture name: {path.name}")
		seen.add(path.name)
		if not path.is_file():
			raise FileNotFoundError(path)
		if sha256(path) != entry["sha256"]:
			raise RuntimeError(f"tyre puncture hash changed: {path}")
		with wave.open(str(path), "rb") as audio:
			shape = (audio.getnchannels(), audio.getframerate(), audio.getsampwidth(), audio.getcomptype())
		if shape != (1, 44100, 2, "NONE"):
			raise RuntimeError(f"unexpected tyre puncture WAV shape {shape}: {path}")
	runtime_folder = "Data\\\\Sound\\\\fx\\\\drivables\\\\foley\\\\tyre_puncture\\\\"
	if runtime_folder not in DEFAULTS.read_text(encoding="utf-8"):
		raise RuntimeError("tyre puncture folder is not the compiled default")
	if "sSndTyrePop=Data\\Sound\\fx\\drivables\\foley\\tyre_puncture\\" not in CONFIG.read_text(encoding="utf-8"):
		raise RuntimeError("tyre puncture folder is not the configured global route")
	print("tyre audio validation: PASS (40 rolling/skid files, 4 puncture variants)")


if __name__ == "__main__":
	main()
