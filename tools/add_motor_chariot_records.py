#!/usr/bin/env python3
"""Author the motor chariot one-body container in the ESP manifest."""

import hashlib
import json
import struct
from copy import deepcopy
from pathlib import Path

from make_esp import build_esp


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
FORM_ID = 0x01000BAD
DONOR_ID = 0x01000B2D
EDID = "DrvMotorChariot"
NAME = "Motor Chariot"
MODEL = "drivables\\motor_chariot\\motor_chariot_onebody.nif"
IDLE_DONOR_ID = 0x01000B2B
IDLES = (
	(0x01000BAE, "DrvChariotBodyIdle", "SpecialIdle_DrvChariotRider.kf"),
	(0x01000BB7, "DrvChariotBodyIdleLeft", "SpecialIdle_DrvChariotRiderLeft.kf"),
	(0x01000BB8, "DrvChariotBodyIdleRight", "SpecialIdle_DrvChariotRiderRight.kf"),
)
IDLE_FOLDER = "Characters\\_male\\IdleAnims\\Drivables\\"
HULK_FORM_ID = 0x01000BB6
HULK_DONOR_ID = 0x01000B04
HULK_EDID = "DrvMotorChariotHulk"
HULK_NAME = "Motor Chariot Wreck"
HULK_MODEL = "drivables\\motor_chariot\\motor_chariot_hulk.nif"
#actor space like the other one-body containers, y is the vehicle's length
BOUNDS = (-81, -309, 0, 81, 95, 96)


def walk_records(group):
	for record in group["records"]:
		yield record
		for child in record.get("children", []):
			yield from walk_records(child)
	for child in group.get("groups", []):
		yield from walk_records(child)


def refresh_metadata(manifest):
	records = [record for group in manifest["groups"] for record in walk_records(group)]
	manifest["record_count"] = len(records)
	next_id = max(int(record["form_id"], 16) & 0xFFFFFF for record in records
		if int(record["form_id"], 16) >> 24 == 1) + 1
	for entry in manifest["header"]["subrecords"]:
		if entry["type"] == "HEDR":
			entry["hex"] = struct.pack("<fII", 1.34, len(records), next_id).hex()
	manifest["expected_sha256"] = ""
	manifest["expected_sha256"] = hashlib.sha256(build_esp(manifest)).hexdigest()


def add_record(manifest):
	containers = next(group for group in manifest["groups"] if group["signature"] == "CONT")
	records = containers["records"]
	donor = next(record for record in records if int(record["form_id"], 16) == DONOR_ID)
	record = deepcopy(donor)
	record["form_id"] = f"{FORM_ID:08X}"
	record["editor_id"] = EDID
	record["subrecords"] = [
		{"type": "EDID", "text": EDID + "\0"},
		{"type": "OBND", "hex": struct.pack("<6h", *BOUNDS).hex()},
		{"type": "FULL", "text": NAME + "\0"},
		{"type": "MODL", "text": MODEL + "\0"},
		next(deepcopy(entry) for entry in donor["subrecords"] if entry["type"] == "DATA"),
	]
	hulk_donor = next(entry for entry in records if int(entry["form_id"], 16) == HULK_DONOR_ID)
	hulk = deepcopy(hulk_donor)
	hulk["form_id"] = f"{HULK_FORM_ID:08X}"
	hulk["editor_id"] = HULK_EDID
	hulk["subrecords"] = [
		{"type": "EDID", "text": HULK_EDID + "\0"},
		{"type": "OBND", "hex": struct.pack("<6h", *BOUNDS).hex()},
		{"type": "FULL", "text": HULK_NAME + "\0"},
		{"type": "MODL", "text": HULK_MODEL + "\0"},
		next(deepcopy(entry) for entry in hulk_donor["subrecords"] if entry["type"] == "DATA"),
	]
	records[:] = [entry for entry in records if int(entry["form_id"], 16) not in (FORM_ID, HULK_FORM_ID)]
	records.append(record)
	records.append(hulk)
	records.sort(key=lambda entry: int(entry["form_id"], 16))
	idles = next(group for group in manifest["groups"] if group["signature"] == "IDLE")
	idle_records = idles["records"]
	donor = next(entry for entry in idle_records if int(entry["form_id"], 16) == IDLE_DONOR_ID)
	idle_ids = {form_id for form_id, _, _ in IDLES}
	idle_records[:] = [entry for entry in idle_records if int(entry["form_id"], 16) not in idle_ids]
	for form_id, edid, model in IDLES:
		idle = deepcopy(donor)
		idle["form_id"] = f"{form_id:08X}"
		idle["editor_id"] = edid
		idle["subrecords"] = [
			{"type": "EDID", "text": edid + "\0"},
			{"type": "MODL", "text": IDLE_FOLDER + model + "\0"},
			*[deepcopy(entry) for entry in donor["subrecords"] if entry["type"] not in ("EDID", "MODL")],
		]
		idle_records.append(idle)
	idle_records.sort(key=lambda entry: int(entry["form_id"], 16))
	refresh_metadata(manifest)


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	add_record(manifest)
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	print(f"{MANIFEST}: CONT {FORM_ID:08X} -> {EDID}, CONT {HULK_FORM_ID:08X} -> {HULK_EDID}, "
		f"IDLE {', '.join(f'{form_id:08X}' for form_id, _, _ in IDLES)}")


if __name__ == "__main__":
	main()
