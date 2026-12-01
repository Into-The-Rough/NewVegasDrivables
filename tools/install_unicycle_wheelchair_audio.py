#!/usr/bin/env python3

import configparser
import hashlib
import json
import shutil
import wave
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT.parent / "DrivablesNVSE-audio-work-unicycle-wheelchair"
OUTPUT_ROOT = ROOT / "mod/sound/fx/drivables"
RECORD = ROOT / "docs/audio/unicycle_wheelchair_runtime_manifest.json"


BANKS = {
	"unicycle": {
		"roll_hard": [
			"unicycle_tarmac_dry_roll_slow", "unicycle_tarmac_dry_roll_fast",
			"unicycle_tarmac_dry_detail",
		],
		"roll_soft": [
			"unicycle_gravel_roll_slow", "unicycle_gravel_roll_fast",
			"unicycle_gravel_detail",
		],
		"skid_hard": ["unicycle_tarmac_dry_skid_a", "unicycle_tarmac_dry_skid_b"],
		"skid_soft": ["unicycle_gravel_skid_a", "unicycle_gravel_skid_b"],
		"bump": ["unicycle_bump_a", "unicycle_bump_b", "unicycle_bump_c"],
		"hard_bump": ["unicycle_bump_e", "unicycle_bump_f", "unicycle_bump_g"],
		"landing": ["unicycle_landing_g", "unicycle_landing_h"],
		"crash": ["unicycle_crash_1", "unicycle_crash_2", "unicycle_crash_3"],
		"get_on": [
			"unicycle_mount_feet", "unicycle_mount_rattle_a", "unicycle_mount_rattle_b",
		],
		"get_off": ["unicycle_dismount_hard", "unicycle_dismount_squeak"],
		"start": [
			"unicycle_start_fast", "unicycle_start_medium_a", "unicycle_start_medium_b",
		],
		"stop": [
			"unicycle_stop_medium", "unicycle_stop_slow", "unicycle_stop_wobble",
		],
	},
	"wheelchair": {
		"roll_hard": [
			"wheelchair_tarmac_dry_roll_slow", "wheelchair_tarmac_dry_roll_fast",
			"wheelchair_tarmac_dry_detail",
		],
		"roll_soft": [
			"wheelchair_gravel_roll_slow", "wheelchair_gravel_roll_fast",
			"wheelchair_gravel_detail",
		],
		"skid_hard": ["wheelchair_tarmac_dry_skid_a", "wheelchair_tarmac_dry_skid_b"],
		"skid_soft": ["wheelchair_gravel_skid_a", "wheelchair_gravel_skid_b"],
		"bump": ["wheelchair_bump_a", "wheelchair_bump_b", "wheelchair_bump_c"],
		"hard_bump": ["wheelchair_bump_e", "wheelchair_bump_f", "wheelchair_bump_g"],
		"landing": [
			"wheelchair_landing_1", "wheelchair_landing_2", "wheelchair_landing_3",
		],
		"crash": [
			"wheelchair_crash_1", "wheelchair_crash_2", "wheelchair_crash_3",
			"wheelchair_crash_4",
		],
		"get_on": ["wheelchair_mount_1", "wheelchair_mount_2"],
		"get_off": ["wheelchair_dismount_3", "wheelchair_dismount_4"],
		"freewheel": ["wheelchair_freewheel_detail", "wheelchair_freewheel_chassis"],
	},
}


SLOT_FOR_BANK = {
	"roll_hard": "roll_hard.wav",
	"roll_soft": "roll_soft.wav",
	"skid_hard": "skid_hard.wav",
	"skid_soft": "skid_soft.wav",
	"bump": "bump.wav",
	"hard_bump": "bump_hard.wav",
	"landing": "landing.wav",
	"crash": "crash.wav",
	"get_on": "get_on.wav",
	"get_off": "get_off.wav",
	"start": "start.wav",
	"stop": "stop.wav",
	"freewheel": "freewheel_loop.wav",
}


VEHICLE_SECTIONS = {
	"unicycle": "Vehicle8",
	"wheelchair": "Vehicle12",
}


RETAINED = {
	"unicycle": {
		"sSndClutch": "none",
		"sSndHorn": "none",
		"sSndPedal": r"Data\Sound\fx\drivables\unicycle\pedal_loop.wav",
		"sSndFreewheel": "none",
		"sSndBrake": r"Data\Sound\fx\drivables\unicycle\brake_loop.wav",
	},
	"wheelchair": {
		"sSndIgnition": r"Data\Sound\fx\drivables\wheelchair\start.wav",
		"sSndDisengage": r"Data\Sound\fx\drivables\wheelchair\stop.wav",
		"sSndClutch": "none",
		"sSndHorn": "none",
		"sSndPedal": r"Data\Sound\fx\drivables\wheelchair\pedal_loop.wav",
		"sSndBrake": r"Data\Sound\fx\drivables\wheelchair\brake_loop.wav",
	},
}


CONFIG_KEYS = {
	"get_on": "sSndDoorEnter",
	"get_off": "sSndDoorExit",
	"start": "sSndIgnition",
	"stop": "sSndDisengage",
	"bump": "sSndBump",
	"hard_bump": "sSndHardBump",
	"landing": "sSndLanding",
	"crash": "sSndCrash",
	"roll_hard": "sSndRollHard",
	"roll_soft": "sSndRollSoft",
	"skid_hard": "sSndSkidHard",
	"skid_soft": "sSndSkidSoft",
	"freewheel": "sSndFreewheel",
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


def runtime_folder(vehicle, bank):
	return f"Data\\Sound\\fx\\drivables\\{vehicle}\\{bank}\\"


def expected_routes(vehicle):
	routes = {
		CONFIG_KEYS[bank]: runtime_folder(vehicle, bank)
		for bank in BANKS[vehicle]
	}
	routes.update(RETAINED[vehicle])
	return routes


def read_config():
	config = configparser.ConfigParser(interpolation=None, strict=False)
	config.optionxform = str
	config.read(ROOT / "config/NewVegasDrivables.ini", encoding="utf-8-sig")
	return config


def check_config():
	config = read_config()
	for vehicle, section_name in VEHICLE_SECTIONS.items():
		section = config[section_name]
		for key, value in expected_routes(vehicle).items():
			if section.get(key) != value:
				raise RuntimeError(f"{section_name}:{key} expected {value}, found {section.get(key)}")


def install_clip(vehicle, bank, index, clip):
	if clip["vehicle"] != vehicle:
		raise RuntimeError(f"{clip['id']} belongs to {clip['vehicle']}, not {vehicle}")
	if clip["slot"] != SLOT_FOR_BANK[bank]:
		raise RuntimeError(f"{clip['id']} cannot populate {vehicle}/{bank}")
	source = WORK / clip["preview"]
	if not source.is_file():
		raise FileNotFoundError(source)
	if sha256(source) != clip["output_sha256"]:
		raise RuntimeError(f"audition hash changed: {clip['id']}")
	check_wav(source)
	name = f"{index:02d}_{clip['id']}.wav"
	destination = OUTPUT_ROOT / vehicle / bank / name
	destination.parent.mkdir(parents=True, exist_ok=True)
	shutil.copyfile(source, destination)
	if sha256(destination) != clip["output_sha256"]:
		raise RuntimeError(f"copy verification failed: {destination}")
	return destination, {
		"vehicle": vehicle,
		"bank": bank,
		"clip_id": clip["id"],
		"library": clip["library"],
		"mode": clip["mode"],
		"source_windows_path": clip["source_windows_path"],
		"source_sha256": clip["source_sha256"],
		"crop_seconds": [clip["start"], clip["end"]],
		"fixed_gain_db": clip["fixed_gain_db"],
		"processing": {
			"target_lufs": clip["target_lufs"],
			"peak_ceiling_dbfs": clip["peak_ceiling"],
			"highpass_hz": clip["highpass"],
			"lowpass_hz": clip["lowpass"],
			"crossfade_seconds": clip["crossfade"] if clip["mode"] == "wrap_loop" else 0,
		},
		"output_stats": clip["output_stats"],
		"runtime_path": f"sound\\fx\\drivables\\{vehicle}\\{bank}\\{name}",
		"runtime_sha256": clip["output_sha256"],
	}


def check_inventory(expected):
	for vehicle, banks in BANKS.items():
		vehicle_root = OUTPUT_ROOT / vehicle
		actual = {
			path.relative_to(OUTPUT_ROOT)
			for bank in banks
			for path in (vehicle_root / bank).glob("*.wav")
		}
		vehicle_expected = {path for path in expected if path.parts[0] == vehicle}
		if actual != vehicle_expected:
			raise RuntimeError(
				f"unexpected {vehicle} runtime bank files: "
				f"{sorted(str(path) for path in actual ^ vehicle_expected)}"
			)


def main():
	manifest_path = WORK / "manifest.json"
	manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
	if manifest.get("integration_status") != "audition only; no runtime files or configuration changed":
		raise RuntimeError("unexpected audition manifest state")
	by_id = {clip["id"]: clip for clip in manifest["clips"]}
	selected = [clip_id for banks in BANKS.values() for ids in banks.values() for clip_id in ids]
	if len(selected) != 61 or len(set(selected)) != len(selected):
		raise RuntimeError("approved selection must contain 61 unique cuts")
	if set(selected) != set(by_id):
		raise RuntimeError("runtime selection must exactly match the approved audition cuts")

	installed = []
	expected = set()
	for vehicle, banks in BANKS.items():
		for bank, clip_ids in banks.items():
			for index, clip_id in enumerate(clip_ids, 1):
				destination, record = install_clip(vehicle, bank, index, by_id[clip_id])
				expected.add(destination.relative_to(OUTPUT_ROOT))
				installed.append(record)
	check_inventory(expected)
	check_config()

	record = {
		"schema_version": 1,
		"source_manifest_sha256": sha256(manifest_path),
		"decision": "all 61 approved real-donor cuts; event pools reroll per trigger and loop pools select per ride start",
		"vehicle_donor_split": {
			"unicycle": "BOOM Grip BIKE tyre and chassis family; Big Room Sound real bicycle handling where approved",
			"wheelchair": "BOOM Grip GENERIC_2 tyre and chassis family; Impact Effects metal-chair and thin-frame contacts",
		},
		"retained_existing": RETAINED,
		"retained_gaps": manifest["gaps"],
		"format": manifest["format"],
		"release_status": "local test only; confirm donor-library redistribution rights before release",
		"runtime_banks": {
			vehicle: {bank: runtime_folder(vehicle, bank) for bank in banks}
			for vehicle, banks in BANKS.items()
		},
		"vehicle_routes": {
			vehicle: expected_routes(vehicle) for vehicle in BANKS
		},
		"installed": installed,
	}
	RECORD.parent.mkdir(parents=True, exist_ok=True)
	RECORD.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
	print(f"installed {len(installed)} runtime files across {sum(len(banks) for banks in BANKS.values())} random banks")


if __name__ == "__main__":
	main()
