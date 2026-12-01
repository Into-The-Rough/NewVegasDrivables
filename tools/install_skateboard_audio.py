#!/usr/bin/env python3

import configparser
import hashlib
import json
import shutil
import wave
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT.parent / "DrivablesNVSE-audio-work-skateboard"
OUTPUT = ROOT / "mod/sound/fx/drivables/skateboard"
RECORD = ROOT / "docs/audio/skateboard_runtime_manifest.json"


BANKS = {
	"roll_hard": [
		"roll_hard_asphalt_a", "roll_hard_asphalt_b", "roll_hard_brick",
		"roll_hard_concrete",
	],
	"roll_soft": ["roll_soft_concrete", "roll_soft_asphalt"],
	"freewheel": [
		"freewheel_bearing_a", "freewheel_bearing_b", "freewheel_bearing_c",
	],
	"brake": ["brake_tail_a", "brake_tail_b", "brake_tail_c"],
	"skid_hard": ["skid_hard_a", "skid_hard_b", "skid_hard_c"],
	"skid_soft": ["skid_soft_a", "skid_soft_b"],
	"bump": ["bump_lay_a", "bump_lay_b", "bump_lay_c", "bump_lay_d"],
	"hard_bump": [
		"hard_bump_tail_a", "hard_bump_tail_b", "hard_bump_tail_c",
		"hard_bump_tail_d",
	],
	"landing": [
		"landing_asphalt_a", "landing_asphalt_b", "landing_asphalt_c",
		"landing_asphalt_d", "landing_asphalt_e",
	],
	"crash": [
		"crash_bail_01_a", "crash_bail_01_b", "crash_bail_01_c",
		"crash_bail_02_a", "crash_bail_02_b", "crash_bail_02_c",
		"crash_roll_away",
	],
	"start": ["start_asphalt_a", "start_asphalt_b", "start_asphalt_c"],
	"stop": ["stop_jumpoff_a", "stop_jumpoff_b", "stop_jumpoff_c"],
	"jump": ["jump_pop_a", "jump_pop_b", "jump_pop_c", "jump_pop_d", "jump_pop_e"],
}


def sha256(path):
	digest = hashlib.sha256()
	with path.open("rb") as stream:
		for block in iter(lambda: stream.read(1024 * 1024), b""):
			digest.update(block)
	return digest.hexdigest()


def check_wav(path):
	with wave.open(str(path), "rb") as audio:
		shape = audio.getnchannels(), audio.getframerate(), audio.getsampwidth(), audio.getcomptype()
	if shape != (1, 44100, 2, "NONE"):
		raise RuntimeError(f"unexpected runtime wav shape {shape}: {path}")


def runtime_folder(bank):
	return f"Data\\Sound\\fx\\drivables\\skateboard\\{bank}\\"


def check_config():
	config = configparser.ConfigParser(interpolation=None, strict=False)
	config.optionxform = str
	config.read(ROOT / "config/NewVegasDrivables.ini", encoding="utf-8-sig")
	section = config["Vehicle6"]
	expected = {
		"sSndIgnition": runtime_folder("start"),
		"sSndDisengage": runtime_folder("stop"),
		"sSndBump": runtime_folder("bump"),
		"sSndHardBump": runtime_folder("hard_bump"),
		"sSndLanding": runtime_folder("landing"),
		"sSndJump": runtime_folder("jump"),
		"sSndCrash": runtime_folder("crash"),
		"sSndRollHard": runtime_folder("roll_hard"),
		"sSndRollSoft": runtime_folder("roll_soft"),
		"sSndSkidHard": runtime_folder("skid_hard"),
		"sSndSkidSoft": runtime_folder("skid_soft"),
		"sSndFreewheel": runtime_folder("freewheel"),
		"sSndBrake": runtime_folder("brake"),
		"sSndPedal": "Data\\Sound\\fx\\drivables\\skateboard\\pedal_loop.wav",
	}
	for key, value in expected.items():
		if section.get(key) != value:
			raise RuntimeError(f"Vehicle6:{key} expected {value}, found {section.get(key)}")


def main():
	manifest_path = WORK / "manifest.json"
	manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
	by_id = {clip["id"]: clip for clip in manifest["clips"]}
	selected = [clip_id for clips in BANKS.values() for clip_id in clips]
	if len(selected) != 48 or len(set(selected)) != len(selected):
		raise RuntimeError("approved skateboard selection must contain 48 unique cuts")
	if set(selected) - set(by_id):
		raise RuntimeError("approved skateboard cuts are missing from the audition manifest")
	if any(clip_id.startswith("push_feet_") for clip_id in selected):
		raise RuntimeError("rejected push textures must never enter the runtime banks")

	installed = []
	for bank, clip_ids in BANKS.items():
		destination_folder = OUTPUT / bank
		destination_folder.mkdir(parents=True, exist_ok=True)
		expected_names = set()
		for index, clip_id in enumerate(clip_ids, 1):
			clip = by_id[clip_id]
			source = WORK / clip["preview"]
			if not source.is_file():
				raise FileNotFoundError(source)
			if sha256(source) != clip["output_sha256"]:
				raise RuntimeError(f"audition hash changed: {clip_id}")
			check_wav(source)
			name = f"{index:02d}_{clip_id}.wav"
			expected_names.add(name)
			destination = destination_folder / name
			shutil.copyfile(source, destination)
			if sha256(destination) != clip["output_sha256"]:
				raise RuntimeError(f"copy verification failed: {destination}")
			installed.append({
				"bank": bank,
				"clip_id": clip_id,
				"source_windows_path": clip["source_windows_path"],
				"source_sha256": clip["source_sha256"],
				"crop_seconds": [clip["start"], clip["end"]],
				"fixed_gain_db": clip["fixed_gain_db"],
				"output_stats": clip["output_stats"],
				"runtime_path": f"sound\\fx\\drivables\\skateboard\\{bank}\\{name}",
				"runtime_sha256": clip["output_sha256"],
			})
		actual_names = {path.name for path in destination_folder.glob("*.wav")}
		if actual_names != expected_names:
			raise RuntimeError(f"unexpected {bank} files: {sorted(actual_names ^ expected_names)}")

	check_config()
	record = {
		"schema_version": 1,
		"source_manifest_sha256": sha256(manifest_path),
		"decision": "all approved non-push cuts; no-repeat event pools and per-loop-start random selection",
		"rejected": [
			"push_feet_a", "push_feet_b", "push_feet_c",
			"all pass-by push recordings because their perspective is baked in",
		],
		"retained_existing": {
			"pedal": "Data\\Sound\\fx\\drivables\\skateboard\\pedal_loop.wav",
		},
		"format": manifest["format"],
		"release_status": "local test only; confirm donor-library redistribution rights before release",
		"runtime_banks": {bank: runtime_folder(bank) for bank in BANKS},
		"installed": installed,
	}
	RECORD.parent.mkdir(parents=True, exist_ok=True)
	RECORD.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
	print(f"installed {len(installed)} skateboard runtime files across {len(BANKS)} random banks")


if __name__ == "__main__":
	main()
