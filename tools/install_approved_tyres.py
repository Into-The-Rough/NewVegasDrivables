#!/usr/bin/env python3

import argparse
import hashlib
import json
import shutil
import wave
from datetime import datetime, timezone
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_WORKING_SET = ROOT.parent / "DrivablesNVSE-audio-work-tyres"
DEFAULT_OUTPUT = ROOT / "mod/sound/fx/drivables/foley/tyres"
DEFAULT_MANIFEST = ROOT / "docs/audio/tyre_runtime_manifest.json"
EXPECTED_BANKS = {"car_a", "car_b", "truck", "motorcycle"}
EXPECTED_ROLES = {
	"hard_roll_slow", "hard_roll_fast", "hard_detail",
	"loose_roll_slow", "loose_roll_fast", "loose_detail",
	"hard_skid_a", "hard_skid_b", "loose_skid_a", "loose_skid_b",
}


def sha256(path):
	digest = hashlib.sha256()
	with path.open("rb") as stream:
		for block in iter(lambda: stream.read(1024 * 1024), b""):
			digest.update(block)
	return digest.hexdigest()


def check_wav(path):
	with wave.open(str(path), "rb") as audio:
		shape = (audio.getnchannels(), audio.getframerate(), audio.getsampwidth(), audio.getcomptype())
	if shape != (1, 44100, 2, "NONE"):
		raise RuntimeError(f"unexpected runtime wav shape {shape}: {path}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--working-set", type=Path, default=DEFAULT_WORKING_SET)
	parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
	parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
	args = parser.parse_args()

	source_manifest = args.working_set / "manifest.json"
	manifest = json.loads(source_manifest.read_text(encoding="utf-8"))
	clips = manifest.get("clips", [])
	if len(clips) != 40:
		raise RuntimeError(f"expected 40 approved tyre clips, found {len(clips)}")

	seen = set()
	installed = []
	coverage = {bank: set() for bank in EXPECTED_BANKS}
	for clip in clips:
		bank = clip.get("bank")
		role = clip.get("role")
		if bank not in EXPECTED_BANKS or role not in EXPECTED_ROLES:
			raise RuntimeError(f"unexpected tyre route {bank}/{role}")
		key = (bank, role)
		if key in seen:
			raise RuntimeError(f"duplicate tyre route {bank}/{role}")
		seen.add(key)
		coverage[bank].add(role)
		source = args.working_set / clip["output"]
		if not source.is_file():
			raise FileNotFoundError(source)
		if sha256(source) != clip["output_sha256"]:
			raise RuntimeError(f"audition hash changed for {bank}/{role}")
		check_wav(source)
		destination = args.output / bank / f"{role}.wav"
		destination.parent.mkdir(parents=True, exist_ok=True)
		shutil.copyfile(source, destination)
		installed.append({
			"bank": bank,
			"role": role,
			"runtime": str(destination.relative_to(ROOT / "mod")).replace("/", "\\"),
			"sha256": sha256(destination),
			"source_sha256": clip["source_sha256"],
			"duration": clip["stats"]["duration"],
			"integrated_lufs": clip["stats"]["integrated_lufs"],
			"true_peak_dbfs": clip["stats"]["true_peak_dbfs"],
		})

	for bank, roles in coverage.items():
		if roles != EXPECTED_ROLES:
			raise RuntimeError(f"{bank} role coverage differs: {sorted(roles)}")
	args.manifest.parent.mkdir(parents=True, exist_ok=True)
	args.manifest.write_text(json.dumps({
		"generated": datetime.now(timezone.utc).isoformat(),
		"source_root": manifest.get("source_root"),
		"licence_status": "local test only; BOOM GRIP redistribution rights not established",
		"format": "mono 44100 Hz 16-bit PCM",
		"selection": {
			"passenger": "car_a/car_b no-repeat rotation per engine session",
			"truck": "flatbed and future vehicles at or above 3000 kg",
			"motorcycle": "motorcycle profiles",
			"skids": "A/B no-repeat rotation per distinct skid episode",
		},
		"files": installed,
	}, indent=2) + "\n", encoding="utf-8")
	print(f"installed tyre audio: {len(installed)} files across {len(coverage)} banks")


if __name__ == "__main__":
	main()
