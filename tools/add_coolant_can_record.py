#!/usr/bin/env python3
#adds the reactor coolant can MISC record DrvReactorCoolant to esp_manifest.json and rebuilds dist/New Vegas Drivables.esm.
#same bounds and weight as DrvJerrycan, it shares the can geometry. safe to rerun
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from add_encounter_records import hexsub, textsub
from make_esp import build_esp, manifest_records, update_metadata

MANIFEST = ROOT / "tools/esp_manifest.json"
FORM_ID = 0x01000C9F
EDITOR_ID = "DrvReactorCoolant"


def coolant():
	return {
		"signature": "MISC",
		"form_id": f"{FORM_ID:08X}",
		"flags": "00000000",
		"revision": "00000000",
		"version": 15,
		"unknown": 0,
		"subrecords": [
			textsub("EDID", EDITOR_ID),
			hexsub("OBND", struct.pack("<6h", -13, -6, 0, 13, 6, 34)),
			textsub("FULL", "Reactor Coolant"),
			textsub("MODL", "drivables\\clutter\\coolant_can.nif"),
			textsub("ICON", "drivables\\interface\\icons\\coolant_can.dds"),
			#value, weight
			hexsub("DATA", struct.pack("<if", 50, 4.0)),
		],
		"editor_id": EDITOR_ID,
	}


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	value = coolant()
	existing = {item.get("editor_id"): item for item in manifest_records(manifest)}
	old = existing.get(EDITOR_ID)
	if old:
		if old["form_id"] != value["form_id"] or old["signature"] != "MISC":
			raise ValueError(f"{EDITOR_ID} already exists as {old['signature']} {old['form_id']}")
		old.clear()
		old.update(value)
	else:
		if FORM_ID in {int(item["form_id"], 16) for item in manifest_records(manifest)}:
			raise ValueError(f"form id {FORM_ID:08X} is taken")
		next(item for item in manifest["groups"] if item["signature"] == "MISC")["records"].append(value)
	update_metadata(manifest)
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	(ROOT / "dist/New Vegas Drivables.esm").write_bytes(build_esp(manifest))
	print(f"{FORM_ID:08X} {EDITOR_ID}, record_count {manifest['record_count']}, sha256 {manifest['expected_sha256']}")


if __name__ == "__main__":
	main()
