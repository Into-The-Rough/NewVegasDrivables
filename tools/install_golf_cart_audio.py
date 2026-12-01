#!/usr/bin/env python3

import configparser
import hashlib
import json
import shutil
import wave
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT.parent / "DrivablesNVSE-audio-work-golf-cart"
OUTPUT = ROOT / "mod/sound/fx/drivables/golfcart"
RECORD = ROOT / "docs/audio/golf_cart_runtime_manifest.json"


SELECTED = {
	"monowheel_low_b": Path("profile/drive_low.wav"),
	"monowheel_mid_a": Path("profile/drive_mid.wav"),
	"monowheel_high_b": Path("profile/drive_high.wav"),
	"reverse_beep_back": Path("reverse_beep.wav"),
	"horn_talaria_short": Path("horn.wav"),
	"mount_a": Path("enter/01_mount_a.wav"),
	"mount_b": Path("enter/02_mount_b.wav"),
	"mount_c": Path("enter/03_mount_c.wav"),
	"mount_d": Path("enter/04_mount_d.wav"),
	"mount_e": Path("exit/01_mount_e.wav"),
	"mount_f": Path("exit/02_mount_f.wav"),
	"mount_g": Path("exit/03_mount_g.wav"),
	"mount_h": Path("exit/04_mount_h.wav"),
}


VEHICLE_CONFIG = {
	"sSndDoorEnter": "Data\\Sound\\fx\\drivables\\golfcart\\enter\\",
	"sSndDoorExit": "Data\\Sound\\fx\\drivables\\golfcart\\exit\\",
	"sSndIgnition": "none",
	"sSndDisengage": "none",
	"sSndClutch": "none",
	"sSndHorn": "Data\\Sound\\fx\\drivables\\golfcart\\horn.wav",
	"sSndBump": "Data\\Sound\\fx\\drivables\\foley\\suspension\\bump\\",
	"sSndHardBump": "Data\\Sound\\fx\\drivables\\foley\\suspension\\hard\\",
	"sSndLanding": "Data\\Sound\\fx\\drivables\\foley\\suspension\\landing\\",
	"sAudioProfile": "golf_cart",
}


PROFILE_CONFIG = {
	"sVehicleProfile": "Vehicle15",
	"sNodeBlend": "crossfade",
	"sCrossfadeCurve": "linear",
	"sLoadCrossfadeCurve": "linear",
	"sMissingOffLoadFallback": "use-on-load",
	"fCrossfadeWidth": "1",
	"fLoadCrossfadeWidth": "1",
	"fProfileBusTrimDb": "0",
	"fPitchMinimum": "0.90",
	"fPitchMaximum": "1.10",
	"fRpmSmoothingSeconds": "0.12",
	"fLoadSmoothingSeconds": "0.18",
	"fEngineMainGainDb": "0",
	"fEngineOffLoadGain": "1",
	"fEngineOnLoadGain": "1",
	"sSample.idle": "Data\\Sound\\fx\\drivables\\golfcart\\profile\\idle_silent.wav",
	"engine.off.count": "0",
	"engine.on.count": "4",
	"engine.on.0": "500|Data\\Sound\\fx\\drivables\\golfcart\\profile\\idle_silent.wav|1",
	"engine.on.1": "1600|Data\\Sound\\fx\\drivables\\golfcart\\profile\\drive_low.wav|1",
	"engine.on.2": "3000|Data\\Sound\\fx\\drivables\\golfcart\\profile\\drive_mid.wav|1",
	"engine.on.3": "4500|Data\\Sound\\fx\\drivables\\golfcart\\profile\\drive_high.wav|1",
	"reversal.count": "1",
	"reversal.0": "Data\\Sound\\fx\\drivables\\golfcart\\reverse_beep.wav|1|1",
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


def read_config(path):
	config = configparser.ConfigParser(interpolation=None, strict=False)
	config.optionxform = str
	config.read(path, encoding="utf-8-sig")
	return config


def check_config():
	vehicle = read_config(ROOT / "config/NewVegasDrivables.ini")["Vehicle15"]
	for key, value in VEHICLE_CONFIG.items():
		if vehicle.get(key) != value:
			raise RuntimeError(f"Vehicle15:{key} expected {value}, found {vehicle.get(key)}")
	audio = read_config(ROOT / "config/NewVegasDrivablesAudio.ini")["AudioProfile.golf_cart"]
	for key, value in PROFILE_CONFIG.items():
		if audio.get(key) != value:
			raise RuntimeError(f"AudioProfile.golf_cart:{key} expected {value}, found {audio.get(key)}")


def install_clip(clip, relative):
	source = WORK / clip["preview"]
	if not source.is_file():
		raise FileNotFoundError(source)
	if sha256(source) != clip["output_sha256"]:
		raise RuntimeError(f"audition hash changed: {clip['id']}")
	check_wav(source)
	destination = OUTPUT / relative
	destination.parent.mkdir(parents=True, exist_ok=True)
	shutil.copyfile(source, destination)
	if sha256(destination) != clip["output_sha256"]:
		raise RuntimeError(f"copy verification failed: {destination}")
	return {
		"clip_id": clip["id"],
		"library": clip["library"],
		"source_windows_path": clip["source_reference"],
		"source_sha256": clip["source_sha256"],
		"crop_seconds": [clip["start"], clip["end"]],
		"fixed_gain_db": clip["fixed_gain_db"],
		"output_stats": clip["output_stats"],
		"runtime_path": f"sound\\fx\\drivables\\golfcart\\{str(relative).replace('/', chr(92))}",
		"runtime_sha256": clip["output_sha256"],
	}


def install_silence():
	destination = OUTPUT / "profile/idle_silent.wav"
	destination.parent.mkdir(parents=True, exist_ok=True)
	with wave.open(str(destination), "wb") as audio:
		audio.setnchannels(1)
		audio.setsampwidth(2)
		audio.setframerate(44100)
		audio.writeframes(bytes(44100 * 6 * 2))
	check_wav(destination)
	with wave.open(str(destination), "rb") as audio:
		if any(audio.readframes(audio.getnframes())):
			raise RuntimeError("Golf Cart idle asset is not silent")
	return {
		"clip_id": "authored_silent_idle",
		"library": "zero-valued PCM",
		"runtime_path": "sound\\fx\\drivables\\golfcart\\profile\\idle_silent.wav",
		"runtime_sha256": sha256(destination),
		"output_stats": {
			"duration": 6.0,
			"sample_rate": 44100,
			"channels": 1,
			"bits": 16,
			"integrated_lufs": None,
			"true_peak_dbfs": None,
		},
	}


def check_inventory(expected):
	actual = {path.relative_to(OUTPUT) for path in OUTPUT.rglob("*.wav")}
	if actual != expected:
		raise RuntimeError(f"unexpected Golf Cart runtime files: {sorted(str(path) for path in actual ^ expected)}")


def main():
	manifest_path = WORK / "manifest.json"
	manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
	if manifest.get("eligible_vehicle") != "15 · Golf Cart":
		raise RuntimeError("wrong audition manifest")
	by_id = {clip["id"]: clip for clip in manifest["clips"]}
	if set(SELECTED) - set(by_id):
		raise RuntimeError("approved Golf Cart cuts are missing from the audition manifest")

	installed = []
	for clip_id, relative in SELECTED.items():
		installed.append(install_clip(by_id[clip_id], relative))
	installed.append(install_silence())
	expected = set(SELECTED.values()) | {Path("profile/idle_silent.wav")}
	check_inventory(expected)
	check_config()

	record = {
		"schema_version": 1,
		"source_manifest_sha256": sha256(manifest_path),
		"decision": "soft compact EV family; stable B/A/B low-mid-high crops; silent at rest; dedicated reverse beep and small horn; quiet random chassis mount pools",
		"rejected_drive_families": ["geared electric transaxle", "light open-vehicle electric drive"],
		"retained_existing": [
			"fleet tyre surface banks",
			"fleet suspension bump, hard-compression and landing banks",
			"fleet collision and tyre-puncture banks",
		],
		"deferred": [
			"power-on cue",
			"power-off cue",
			"full-size EV door recordings",
		],
		"format": manifest["format"],
		"profile": PROFILE_CONFIG,
		"vehicle_routes": VEHICLE_CONFIG,
		"installed": installed,
	}
	RECORD.parent.mkdir(parents=True, exist_ok=True)
	RECORD.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
	print(f"installed {len(installed)} Golf Cart runtime files")


if __name__ == "__main__":
	main()
