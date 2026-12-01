#!/usr/bin/env python3

import configparser
import hashlib
import json
import shutil
import wave
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT.parent / "DrivablesNVSE-audio-work-vertibird"
OUTPUT = ROOT / "mod/sound/fx/drivables/vertibird"
RECORD = ROOT / "docs/audio/vertibird_runtime_manifest.json"

SELECTED = {
	"idle_military_a": ("rotor_idle_lp.wav",),
	"cruise_military_interior": ("rotor_cruise_lp.wav",),
	"strain_military": ("rotor_strain_lp.wav",),
	"lateral_cargo_a": ("lateral/lateral_a.wav", "blades_lp.wav"),
	"lateral_cargo_b": ("lateral/lateral_b.wav",),
	"wind_mechanical": ("wind/wind_a.wav", "wind_rush_lp.wav"),
	"wind_turbulence": ("wind/wind_b.wav",),
	"startup_exterior_a": ("startup/startup_a.wav", "takeoff.wav"),
	"startup_exterior_b": ("startup/startup_b.wav",),
	"landing_four_blade": ("landing/landing_a.wav", "land.wav"),
	"landing_two_blade": ("landing/landing_b.wav",),
	"landing_rescue": ("landing/landing_c.wav",),
	"slap_cargo_a": ("blade_slap/slap_a.wav", "blade_slap.wav"),
	"slap_cargo_b": ("blade_slap/slap_b.wav",),
	"slap_cargo_c": ("blade_slap/slap_c.wav",),
	"slap_distant_a": ("blade_slap/slap_d.wav",),
	"slap_distant_b": ("blade_slap/slap_e.wav",),
	"cinematic_01": ("cinematic/cinematic_01.wav",),
	"cinematic_02": ("cinematic/cinematic_02.wav",),
	"cinematic_03": ("cinematic/cinematic_03.wav",),
	"cinematic_04": ("cinematic/cinematic_04.wav",),
	"cinematic_05": ("cinematic/cinematic_05.wav",),
	"cinematic_06": ("cinematic/cinematic_06.wav",),
	"cinematic_07": ("cinematic/cinematic_07.wav",),
	"cinematic_08": ("cinematic/cinematic_08.wav",),
	"cinematic_09": ("cinematic/cinematic_09.wav",),
	"cinematic_10": ("cinematic/cinematic_10.wav",),
	"airframe_mechanical": ("airframe/airframe_a.wav",),
	"airframe_turbulence": ("airframe/airframe_b.wav", "airframe_rattle_lp.wav"),
	"wash_cargo_a": ("wash/wash_a.wav", "rotor_wash_lp.wav"),
	"wash_cargo_b": ("wash/wash_b.wav",),
}

EXPECTED_BANKS = {
	"startup": {"startup_a.wav", "startup_b.wav"},
	"landing": {"landing_a.wav", "landing_b.wav", "landing_c.wav"},
	"lateral": {"lateral_a.wav", "lateral_b.wav"},
	"wind": {"wind_a.wav", "wind_b.wav"},
	"blade_slap": {f"slap_{letter}.wav" for letter in "abcde"},
	"cinematic": {f"cinematic_{number:02}.wav" for number in range(1, 11)},
	"airframe": {"airframe_a.wav", "airframe_b.wav"},
	"wash": {"wash_a.wav", "wash_b.wav"},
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


def runtime_folder(name):
	return f"Data\\Sound\\fx\\drivables\\vertibird\\{name}\\"


def check_config():
	config = configparser.ConfigParser(interpolation=None, strict=False)
	config.optionxform = str
	config.read(ROOT / "config/NewVegasDrivables.ini", encoding="utf-8-sig")
	section = config["Vehicle20"]
	expected = {
		"sSndIgnition": runtime_folder("startup"),
		"sSndDisengage": runtime_folder("landing"),
		"sSndHoverStrain": runtime_folder("lateral"),
		"bIgnitionOverridesProfile": "1",
	}
	for key, value in expected.items():
		if section.get(key) != value:
			raise RuntimeError(f"Vehicle20:{key} expected {value}, found {section.get(key)}")

	audio = configparser.ConfigParser(interpolation=None, strict=False)
	audio.optionxform = str
	audio.read(ROOT / "config/NewVegasDrivablesAudio.ini", encoding="utf-8-sig")
	profile = audio["AudioProfile.vertibird"]
	if profile.get("fProfileBusTrimDb") != "0":
		raise RuntimeError("Vertibird profile bus trim must be 0 dB")
	for key in ("sSample.start", "fStartSeconds", "sSample.shutdown", "fShutdownSeconds"):
		if key in profile:
			raise RuntimeError(f"Vertibird lifecycle cue must be unmanaged: {key}")


def main():
	manifest_path = WORK / "manifest.json"
	manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
	by_id = {clip["id"]: clip for clip in manifest["clips"]}
	if set(SELECTED) - set(by_id):
		raise RuntimeError("approved Vertibird cuts are missing from the audition manifest")
	if len(SELECTED) != 31 or sum(len(paths) for paths in SELECTED.values()) != 38:
		raise RuntimeError("Vertibird selection count changed")

	installed = []
	for clip_id, destinations in SELECTED.items():
		clip = by_id[clip_id]
		source = WORK / clip["preview"]
		if not source.is_file():
			raise FileNotFoundError(source)
		if sha256(source) != clip["output_sha256"]:
			raise RuntimeError(f"audition hash changed: {clip_id}")
		check_wav(source)
		for relative in destinations:
			destination = OUTPUT / relative
			destination.parent.mkdir(parents=True, exist_ok=True)
			shutil.copyfile(source, destination)
			if sha256(destination) != clip["output_sha256"]:
				raise RuntimeError(f"copy verification failed: {destination}")
			installed.append({
				"clip_id": clip_id,
				"library": clip["library"],
				"source_windows_path": clip["source_windows_path"],
				"source_sha256": clip["source_sha256"],
				"crop_seconds": [clip["start"], clip["end"]],
				"fixed_gain_db": clip["fixed_gain_db"],
				"output_stats": clip["output_stats"],
				"runtime_path": f"sound\\fx\\drivables\\vertibird\\{relative.replace('/', chr(92))}",
				"runtime_sha256": clip["output_sha256"],
			})

	for bank, expected in EXPECTED_BANKS.items():
		actual = {path.name for path in (OUTPUT / bank).glob("*.wav")}
		if actual != expected:
			raise RuntimeError(f"unexpected {bank} files: {sorted(actual ^ expected)}")
	check_config()

	record = {
		"schema_version": 1,
		"source_manifest_sha256": sha256(manifest_path),
		"decision": "fixed military core; engine no-repeat pools; ten-percent cinematic hard-manoeuvre accent",
		"format": manifest["format"],
		"release_status": "local test only; confirm donor-library redistribution rights before release",
		"runtime_banks": {name: runtime_folder(name) for name in EXPECTED_BANKS},
		"fixed_core": {
			"idle": "Data\\Sound\\fx\\drivables\\vertibird\\rotor_idle_lp.wav",
			"cruise": "Data\\Sound\\fx\\drivables\\vertibird\\rotor_cruise_lp.wav",
			"strain": "Data\\Sound\\fx\\drivables\\vertibird\\rotor_strain_lp.wav",
		},
		"installed": installed,
		"deferred": ["nacelle tilt", "gun loop", "horn", "hatch", "physical impacts"],
	}
	RECORD.parent.mkdir(parents=True, exist_ok=True)
	RECORD.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
	print(f"installed {len(installed)} Vertibird runtime files from {len(SELECTED)} approved cuts")


if __name__ == "__main__":
	main()
