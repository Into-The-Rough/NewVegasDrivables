#!/usr/bin/env python3

import configparser
import hashlib
import json
import shutil
import wave
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT.parent / "DrivablesNVSE-audio-work-motorcycle"
OUTPUT = ROOT / "mod/sound/fx/drivables/motorcycle"
RECORD = ROOT / "docs/audio/motorcycle_runtime_manifest.json"


PROFILE = {
	"startup_750_clean": "profile/start.wav",
	"idle_750_a": "profile/idle.wav",
	"load_750_low_test": "profile/engine_low.wav",
	"load_750_mid_test": "profile/engine_mid.wav",
	"load_750_high_test": "profile/engine_high.wav",
	"shutdown_750_stationary": "profile/shutdown.wav",
}


BANKS = {
	"bump": [
		"chassis_bump_a", "chassis_bump_b", "chassis_bump_c", "chassis_bump_e",
	],
	"hard_bump": [
		"chassis_bump_d", "chassis_bump_f", "chassis_bump_g", "chassis_bump_h",
	],
	"crash": [
		*[f"rr_head_01_take_{take}" for take in range(1, 5)],
		*[f"rr_head_02_take_{take}" for take in range(1, 5)],
		*[f"rr_rear_01_take_{take}" for take in range(1, 5)],
		*[f"rr_rear_02_take_{take}" for take in range(1, 5)],
		*[f"rr_roll_single_01_take_{take}" for take in range(1, 5)],
		*[f"rr_roll_single_02_take_{take}" for take in range(1, 5)],
	],
}


REJECTED = [
	"22 750Cc Motorcycle Pass By At Slow Speed [Sound Fx].wav",
	"23 750Cc Motorcycle Pull Up And Shut Off [Sound Fx].wav",
]


RETAINED = {
	"sSndClutch": r"Data\Sound\fx\drivables\motorcycle\clutch.wav",
	"sSndHorn": r"Data\Sound\fx\drivables\motorcycle\horn.wav",
	"sSndLanding": "Data\\Sound\\fx\\drivables\\foley\\suspension\\landing\\",
}


PROFILE_CONFIG = {
	"sNodeBlend": "switch",
	"fProfileBusTrimDb": "-1",
	"fPitchMinimum": "0.70",
	"fPitchMaximum": "1.45",
	"fEngineMainGainDb": "0",
	"fEngineOffLoadGain": "0.82",
	"fEngineOnLoadGain": "1",
	"sSample.idle": r"Data\Sound\fx\drivables\motorcycle\profile\idle.wav",
	"sSample.start": r"Data\Sound\fx\drivables\motorcycle\profile\start.wav",
	"fStartSeconds": "4.200",
	"sSample.shutdown": r"Data\Sound\fx\drivables\motorcycle\profile\shutdown.wav",
	"fShutdownSeconds": "5.750",
	"engine.off.count": "4",
	"engine.off.0": r"1300|Data\Sound\fx\drivables\motorcycle\profile\idle.wav|1",
	"engine.off.1": r"2500|Data\Sound\fx\drivables\motorcycle\profile\engine_low.wav|1",
	"engine.off.2": r"5000|Data\Sound\fx\drivables\motorcycle\profile\engine_mid.wav|1",
	"engine.off.3": r"8000|Data\Sound\fx\drivables\motorcycle\profile\engine_high.wav|1",
	"engine.on.count": "4",
	"engine.on.0": r"1300|Data\Sound\fx\drivables\motorcycle\profile\idle.wav|1",
	"engine.on.1": r"2500|Data\Sound\fx\drivables\motorcycle\profile\engine_low.wav|1",
	"engine.on.2": r"5000|Data\Sound\fx\drivables\motorcycle\profile\engine_mid.wav|1",
	"engine.on.3": r"8000|Data\Sound\fx\drivables\motorcycle\profile\engine_high.wav|1",
	"exhaust.off.count": "0",
	"exhaust.on.count": "0",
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
	return f"Data\\Sound\\fx\\drivables\\motorcycle\\{bank}\\"


def read_config(path):
	config = configparser.ConfigParser(interpolation=None, strict=False)
	config.optionxform = str
	config.read(path, encoding="utf-8-sig")
	return config


def check_config():
	config = read_config(ROOT / "config/NewVegasDrivables.ini")
	section = config["Vehicle4"]
	expected = {
		"sSndIgnition": "none",
		"sSndDisengage": "none",
		"sSndBump": runtime_folder("bump"),
		"sSndHardBump": runtime_folder("hard_bump"),
		"sSndCrash": runtime_folder("crash"),
		"sAudioProfile": "motorcycle",
		**RETAINED,
	}
	for key, value in expected.items():
		if section.get(key) != value:
			raise RuntimeError(f"Vehicle4:{key} expected {value}, found {section.get(key)}")

	audio = read_config(ROOT / "config/NewVegasDrivablesAudio.ini")
	profile = audio["AudioProfile.motorcycle"]
	for key, value in PROFILE_CONFIG.items():
		if profile.get(key) != value:
			raise RuntimeError(f"AudioProfile.motorcycle:{key} expected {value}, found {profile.get(key)}")


def install_clip(clip, relative):
	source = WORK / clip["preview"]
	if not source.is_file():
		raise FileNotFoundError(source)
	if sha256(source) != clip["output_sha256"]:
		raise RuntimeError(f"audition hash changed: {clip['id']}")
	if any(f"!{name}" in clip["source_reference"] for name in REJECTED):
		raise RuntimeError(f"rejected Hot Ideas source selected: {clip['id']}")
	check_wav(source)
	destination = OUTPUT / relative
	destination.parent.mkdir(parents=True, exist_ok=True)
	shutil.copyfile(source, destination)
	if sha256(destination) != clip["output_sha256"]:
		raise RuntimeError(f"copy verification failed: {destination}")
	return {
		"clip_id": clip["id"],
		"bank": relative.parts[0],
		"library": clip["library"],
		"source_windows_path": clip["source_reference"],
		"source_sha256": clip["source_sha256"],
		"crop_seconds": [clip["start"], clip["end"]],
		"fixed_gain_db": clip["fixed_gain_db"],
		"output_stats": clip["output_stats"],
		"runtime_path": f"sound\\fx\\drivables\\motorcycle\\{str(relative).replace('/', chr(92))}",
		"runtime_sha256": clip["output_sha256"],
	}


def main():
	#historical 750cc installer must reject the replacement profile before overwriting any assets.
	check_config()
	manifest_path = WORK / "manifest.json"
	manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
	if manifest.get("rejected_hot_ideas") != REJECTED:
		raise RuntimeError("audition rejection record does not match the approved exclusion")
	by_id = {clip["id"]: clip for clip in manifest["clips"]}
	selected = [*PROFILE, *[clip_id for clips in BANKS.values() for clip_id in clips]]
	if len(selected) != 38 or len(set(selected)) != len(selected):
		raise RuntimeError("approved motorcycle selection must contain 38 unique cuts")
	if set(selected) - set(by_id):
		raise RuntimeError("approved motorcycle cuts are missing from the audition manifest")
	if any(any(f"!{name}" in clip["source_reference"] for name in REJECTED)
		for clip in manifest["clips"]):
		raise RuntimeError("rejected Hot Ideas source remains in the audition manifest")

	installed = []
	for clip_id, relative in PROFILE.items():
		installed.append(install_clip(by_id[clip_id], Path(relative)))
	for bank, clip_ids in BANKS.items():
		expected_names = set()
		for index, clip_id in enumerate(clip_ids, 1):
			name = f"{index:02d}_{clip_id}.wav"
			expected_names.add(name)
			installed.append(install_clip(by_id[clip_id], Path(bank) / name))
		actual_names = {path.name for path in (OUTPUT / bank).glob("*.wav")}
		if actual_names != expected_names:
			raise RuntimeError(f"unexpected {bank} files: {sorted(actual_names ^ expected_names)}")

	profile_names = {Path(relative).name for relative in PROFILE.values()}
	actual_profile_names = {path.name for path in (OUTPUT / "profile").glob("*.wav")}
	if actual_profile_names != profile_names:
		raise RuntimeError(f"unexpected profile files: {sorted(actual_profile_names ^ profile_names)}")
	check_config()

	record = {
		"schema_version": 1,
		"source_manifest_sha256": sha256(manifest_path),
		"decision": "750cc lifecycle and four-node engine bank; dedicated no-repeat Grip bump banks; compact Road Rage bailout pool",
		"rejected": REJECTED,
		"retained_existing": RETAINED,
		"retired_routes": {
			"sSndIgnition": r"Data\Sound\fx\drivables\motorcycle\ignition.wav",
			"sSndDisengage": r"Data\Sound\fx\drivables\motorcycle\disengage.wav",
		},
		"format": manifest["format"],
		"release_status": "local test only; Road Rage source licence is unresolved and donor redistribution rights require confirmation",
		"runtime_banks": {bank: runtime_folder(bank) for bank in BANKS},
		"profile": PROFILE_CONFIG,
		"installed": installed,
		"deferred": [
			"eight long complex rollover cuts need a separate severe-crash route",
			"eight road scrapes need a continuous scrape state",
			"750cc on-load and off-load dyno banks",
			"isolated motorcycle chain and transmission loops",
			"mount, dismount and kickstand actions",
			"isolated real gear shifts",
			"motorcycle-specific landing or bottom-out",
			"motorcycle-only horn",
		],
	}
	RECORD.parent.mkdir(parents=True, exist_ok=True)
	RECORD.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
	print(f"installed {len(installed)} motorcycle runtime files across one profile and {len(BANKS)} random banks")


if __name__ == "__main__":
	main()
