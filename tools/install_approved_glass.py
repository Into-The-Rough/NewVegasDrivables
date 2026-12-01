#!/usr/bin/env python3

import hashlib
import json
import shutil
import wave
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT.parent / "DrivablesNVSE-audio-work-glass"
RECORD = ROOT / "docs/audio/glass_runtime_manifest.json"

SELECTED = {
	"windows": {
		"window_impact_cd3_07_take_01": "auto_window_take_01.wav",
		"window_impact_cd3_07_take_03": "auto_window_take_03.wav",
		"window_impact_cd3_07_take_05": "auto_window_take_05.wav",
		"window_impact_cd3_07_take_07": "auto_window_take_07.wav",
		"window_impact_cd3_07_take_10": "auto_window_take_10.wav",
		"window_impact_cd3_07_take_11": "auto_window_take_11.wav",
		"window_impact_cd2_05_take_05": "front_window_take_05.wav",
		"window_impact_cd2_05_take_07": "front_window_take_07.wav",
		"window_impact_cd2_05_take_08": "front_window_take_08.wav",
	},
	"headlamps": {
		"headlamp_impact_cd3_08_take_01": "auto_headlamp_take_01.wav",
		"headlamp_impact_cd3_08_take_03": "auto_headlamp_take_03.wav",
		"headlamp_impact_cd3_08_take_04": "auto_headlamp_take_04.wav",
		"headlamp_impact_cd3_08_take_06": "auto_headlamp_take_06.wav",
		"headlamp_impact_cd3_08_take_08": "auto_headlamp_take_08.wav",
		"headlamp_impact_cd2_05_take_01": "headlamp_metal_take_01.wav",
		"headlamp_impact_cd2_05_take_03": "headlamp_metal_take_03.wav",
		"headlamp_impact_cd2_05_take_04": "headlamp_metal_take_04.wav",
	},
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


def main():
	manifest_path = WORK / "manifest.json"
	manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
	by_id = {clip["id"]: clip for clip in manifest["clips"]}
	selected_ids = {clip_id for bank in SELECTED.values() for clip_id in bank}
	if selected_ids - set(by_id):
		raise RuntimeError("approved glass cuts are missing from the audition manifest")
	installed = []
	for bank_name, bank in SELECTED.items():
		bank_output = ROOT / "mod/sound/fx/drivables/foley/glass" / bank_name
		bank_output.mkdir(parents=True, exist_ok=True)
		for clip_id, name in bank.items():
			clip = by_id[clip_id]
			source = WORK / clip["preview"]
			if sha256(source) != clip["output_sha256"]:
				raise RuntimeError(f"audition hash changed: {clip_id}")
			check_wav(source)
			destination = bank_output / name
			shutil.copyfile(source, destination)
			if sha256(destination) != clip["output_sha256"]:
				raise RuntimeError(f"copy verification failed: {name}")
			installed.append({
				"bank": bank_name,
				"clip_id": clip_id,
				"library": clip["library"],
				"source_windows_path": clip["source_windows_path"],
				"source_sha256": clip["source_sha256"],
				"crop_seconds": [clip["start"], clip["end"]],
				"fixed_gain_db": clip["fixed_gain_db"],
				"audition_sha256": clip["output_sha256"],
				"runtime_path": f"sound\\fx\\drivables\\foley\\glass\\{bank_name}\\{name}",
			})
		expected = set(bank.values())
		actual = {path.name for path in bank_output.glob("*.wav")}
		if actual != expected:
			raise RuntimeError(f"unexpected runtime {bank_name} files: {sorted(actual ^ expected)}")
	record = {
		"schema_version": 1,
		"source_manifest_sha256": sha256(manifest_path),
		"decision": "independent no-repeat random pools: nine window smashes and eight headlamp smashes",
		"rejected": "Tonsturm Car Windscreen Breaking 01-10; laminated cracking does not match immediate panel removal",
		"format": "mono 44100 Hz 16-bit PCM; fixed-gain match; no compression or limiting",
		"runtime_folders": {
			"windows": "Data\\Sound\\fx\\drivables\\foley\\glass\\windows\\",
			"headlamps": "Data\\Sound\\fx\\drivables\\foley\\glass\\headlamps\\",
		},
		"installed": installed,
	}
	RECORD.parent.mkdir(parents=True, exist_ok=True)
	RECORD.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
	print(f"installed {len(installed)} approved glass cuts")


if __name__ == "__main__":
	main()
