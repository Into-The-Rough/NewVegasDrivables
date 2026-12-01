#!/usr/bin/env python3

import configparser
import hashlib
import json
import shutil
import wave
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT.parent / "DrivablesNVSE-audio-work-bicycle"
OUTPUT = ROOT / "mod/sound/fx/drivables/bicycle"
RECORD = ROOT / "docs/audio/bicycle_runtime_manifest.json"


BANKS = {
	"roll_hard": [
		"roll_hard_fast_a", "roll_hard_fast_b", "roll_hard_fast_c",
		"roll_hard_med_a", "roll_hard_med_b",
	],
	"roll_soft": ["roll_soft_slow_a", "roll_soft_slow_b"],
	"pedal": ["pedal_med_a", "pedal_med_b", "pedal_slow"],
	"freewheel": [
		"freewheel_clicks_fast", "freewheel_clicks_med", "freewheel_clicks_slow",
	],
	"brake": ["brake_squeak_med_a", "brake_squeak_med_b", "brake_squeak_slow"],
	"bump": ["bump_rattle_a", "bump_rattle_b", "bump_rattle_c", "bump_rattle_d"],
	"hard_bump": [
		"hard_bump_handling_a", "hard_bump_handling_b",
		"hard_bump_handling_c", "hard_bump_handling_d",
	],
	"landing": ["landing_drop_a", "landing_drop_b", "landing_drop_c", "landing_drop_d"],
	"crash": ["crash_drop_a", "crash_drop_b", "crash_drop_c", "crash_drop_d"],
	"get_on": [
		"get_on_pickup_a", "get_on_pickup_b", "get_on_kickstand_a",
		"get_on_kickstand_b", "get_on_kickstand_c",
	],
	"get_off": [
		"get_off_walk_hard", "get_off_walk_squeak", "get_off_setdown_a",
		"get_off_setdown_b", "get_off_setdown_c",
	],
	"start": ["start_fast", "start_med_a", "start_med_b"],
	"stop": ["stop_med", "stop_slow", "stop_crawl"],
}


RETAINED = {
	"sSndClutch": r"Data\Sound\fx\drivables\bicycle\shift.wav",
	"sSndHorn": r"Data\Sound\fx\drivables\bicycle\bell.wav",
	"sSndSkidHard": r"Data\Sound\fx\drivables\bicycle\skid_hard.wav",
	"sSndSkidSoft": r"Data\Sound\fx\drivables\bicycle\skid_soft.wav",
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
	return f"Data\\Sound\\fx\\drivables\\bicycle\\{bank}\\"


def check_config():
	config = configparser.ConfigParser(interpolation=None, strict=False)
	config.optionxform = str
	config.read(ROOT / "config/NewVegasDrivables.ini", encoding="utf-8-sig")
	section = config["Vehicle3"]
	expected = {
		"sSndDoorEnter": runtime_folder("get_on"),
		"sSndDoorExit": runtime_folder("get_off"),
		"sSndIgnition": runtime_folder("start"),
		"sSndDisengage": runtime_folder("stop"),
		"sSndBump": runtime_folder("bump"),
		"sSndHardBump": runtime_folder("hard_bump"),
		"sSndLanding": runtime_folder("landing"),
		"sSndCrash": runtime_folder("crash"),
		"sSndRollHard": runtime_folder("roll_hard"),
		"sSndRollSoft": runtime_folder("roll_soft"),
		"sSndPedal": runtime_folder("pedal"),
		"sSndFreewheel": runtime_folder("freewheel"),
		"sSndBrake": runtime_folder("brake"),
		**RETAINED,
	}
	for key, value in expected.items():
		if section.get(key) != value:
			raise RuntimeError(f"Vehicle3:{key} expected {value}, found {section.get(key)}")


def main():
	manifest_path = WORK / "manifest.json"
	manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
	by_id = {clip["id"]: clip for clip in manifest["clips"]}
	selected = [clip_id for clips in BANKS.values() for clip_id in clips]
	if len(selected) != 48 or len(set(selected)) != len(selected):
		raise RuntimeError("approved bicycle selection must contain 48 unique cuts")
	if set(selected) != set(by_id):
		raise RuntimeError("runtime selection must exactly match the approved audition cuts")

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
				"mode": clip["mode"],
				"source_windows_path": clip["source_windows_path"],
				"source_sha256": clip["source_sha256"],
				"crop_seconds": [clip["start"], clip["end"]],
				"processing": {
					"target_lufs": clip["target_lufs"],
					"peak_ceiling_dbfs": clip["peak_ceiling"],
					"highpass_hz": clip["highpass"],
					"lowpass_hz": clip["lowpass"],
					"crossfade_seconds": clip["crossfade"] if clip["mode"] == "loop" else 0,
				},
				"output_stats": clip["output_stats"],
				"runtime_path": f"sound\\fx\\drivables\\bicycle\\{bank}\\{name}",
				"runtime_sha256": clip["output_sha256"],
			})
		actual_names = {path.name for path in destination_folder.glob("*.wav")}
		if actual_names != expected_names:
			raise RuntimeError(f"unexpected {bank} files: {sorted(actual_names ^ expected_names)}")

	check_config()
	record = {
		"schema_version": 1,
		"source_manifest_sha256": sha256(manifest_path),
		"decision": "all 48 approved audition cuts; event pools reroll per trigger and loops select per start",
		"retained_existing": RETAINED,
		"format": manifest["format"],
		"release_status": "local test only; confirm donor-library redistribution rights before release",
		"runtime_banks": {bank: runtime_folder(bank) for bank in BANKS},
		"installed": installed,
	}
	RECORD.parent.mkdir(parents=True, exist_ok=True)
	RECORD.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
	print(f"installed {len(installed)} bicycle runtime files across {len(BANKS)} random banks")


if __name__ == "__main__":
	main()
