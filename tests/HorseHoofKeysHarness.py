"""ensure fast gaits have one code-driven hoof cadence source."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from update_horse_hoof_keys import CREATURE, FAST_HOOF_FRAMES, validate
from export_esp_manifest import export_manifest
from make_esp import manifest_records


sounds = [record for record in manifest_records(export_manifest(ROOT / "dist/New Vegas Drivables.esm"))
	if record.get("editor_id") == "DrvHorseFootstep"]
assert len(sounds) == 1 and sounds[0]["signature"] == "SOUN"
assert sounds[0]["form_id"] == "01000C33"
print("hoof binding resolves the shipped DrvHorseFootstep SOUN")


for name in FAST_HOOF_FRAMES:
	sequence, notes = validate(CREATURE / name, name)
	assert not notes
	assert sequence.stop_time > sequence.start_time
	print(f"{name}: native hoof notes removed")

source = (ROOT / "Drivables.cpp").read_text()
assert source.count("StepFastHooves") == 2
assert source.count("PlayHorseHoofSound(mount, hoofPlayback)") == 2
assert "livingMountFastHooves" in source
print("fast hoof clips use only the player/ai direct SOUN cadence")
