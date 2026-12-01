#!/usr/bin/env python3

import hashlib
import json
import shutil
import wave
import configparser
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT.parent / "DrivablesNVSE-audio-work-suspension"
OUTPUT = ROOT / "mod/sound/fx/drivables/foley/suspension"
RECORD = ROOT / "docs/audio/suspension_runtime_manifest.json"
EXPECTED = {"bump": 4, "hard": 4, "landing": 4}
VEHICLE_SECTIONS = (
	"Vehicle1", "Vehicle2", "Vehicle4", "Vehicle7", "Vehicle9", "Vehicle10",
	"Vehicle11", "Vehicle13", "Vehicle14", "Vehicle15", "Vehicle16",
)


def sha256(path):
	digest = hashlib.sha256()
	with Path(path).open("rb") as stream:
		for block in iter(lambda: stream.read(1024 * 1024), b""):
			digest.update(block)
	return digest.hexdigest()


def check_wav(path):
	with wave.open(str(path), "rb") as audio:
		shape = audio.getnchannels(), audio.getframerate(), audio.getsampwidth(), audio.getcomptype()
	if shape != (1, 44100, 2, "NONE"):
		raise RuntimeError(f"unexpected runtime wav shape {shape}: {path}")


def check_config():
	config = configparser.ConfigParser(interpolation=None, strict=False)
	config.optionxform = str
	config.read(ROOT / "config/NewVegasDrivables.ini", encoding="utf-8-sig")
	expected = {
		"sSndBump": "Data\\Sound\\fx\\drivables\\foley\\suspension\\bump\\",
		"sSndHardBump": "Data\\Sound\\fx\\drivables\\foley\\suspension\\hard\\",
		"sSndLanding": "Data\\Sound\\fx\\drivables\\foley\\suspension\\landing\\",
	}
	for section_name in VEHICLE_SECTIONS:
		section = config[section_name]
		for key, value in expected.items():
			if section.get(key) != value:
				raise RuntimeError(f"{section_name}:{key} expected {value}, found {section.get(key)}")


def main():
	manifest_path = WORK / "manifest.json"
	manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
	check_config()
	installed = []
	for bank, count in EXPECTED.items():
		clips = [clip for clip in manifest["clips"] if clip["bank"] == bank]
		if len(clips) != count:
			raise RuntimeError(f"expected {count} {bank} clips, found {len(clips)}")
		folder = OUTPUT / bank
		folder.mkdir(parents=True, exist_ok=True)
		expected_names = set()
		for clip in clips:
			source = WORK / clip["preview"]
			if sha256(source) != clip["output_sha256"]:
				raise RuntimeError(f"audition hash changed: {clip['id']}")
			check_wav(source)
			name = f"{clip['id']}.wav"
			expected_names.add(name)
			destination = folder / name
			shutil.copyfile(source, destination)
			if sha256(destination) != clip["output_sha256"]:
				raise RuntimeError(f"copy verification failed: {destination}")
			installed.append({
				"bank": bank,
				"clip_id": clip["id"],
				"layers": clip["layers"],
				"fixed_gain_db": clip["fixed_gain_db"],
				"output_stats": clip["output_stats"],
				"runtime_sha256": clip["output_sha256"],
				"runtime_path": f"sound\\fx\\drivables\\foley\\suspension\\{bank}\\{name}",
			})
		actual_names = {path.name for path in folder.glob("*.wav")}
		if actual_names != expected_names:
			raise RuntimeError(f"unexpected {bank} files: {sorted(actual_names ^ expected_names)}")
	record = {
		"schema_version": 1,
		"source_manifest_sha256": sha256(manifest_path),
		"decision": "independent engine-randomised banks for bump, hard compression and landing/bottom-out",
		"format": manifest["format"],
		"release_status": "local test only; confirm Impact Effects distribution licence before release",
		"runtime_banks": manifest["runtime_banks"],
		"installed": installed,
	}
	RECORD.parent.mkdir(parents=True, exist_ok=True)
	RECORD.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
	print(f"installed {len(installed)} suspension cuts")


if __name__ == "__main__":
	main()
