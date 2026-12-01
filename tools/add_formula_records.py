#!/usr/bin/env python3
"""Author the Formula racer one-body container and its wreck in the ESP manifest."""

import hashlib
import json
import struct
from copy import deepcopy
from pathlib import Path

from make_esp import build_esp


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
FORM_ID = 0x01000BBB
DONOR_ID = 0x01000ADF
EDID = "DrvFormula"
NAME = "Formula Racer"
MODEL = "drivables\\formula\\formula_onebody.nif"
HULK_FORM_ID = 0x01000BBC
HULK_DONOR_ID = 0x01000AE0
HULK_EDID = "DrvFormulaHulk"
HULK_NAME = "Formula Racer Wreck"
HULK_MODEL = "drivables\\formula\\formula_hulk.nif"
#actor space like the other one-body containers, y is the vehicle's length
BOUNDS = (-64, -150, 0, 64, 131, 97)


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
	for sub in manifest["header"]["subrecords"]:
		if sub["type"] == "HEDR":
			sub["hex"] = struct.pack("<fII", 1.34, len(records), next_id).hex()
	manifest.pop("expected_sha256", None)
	manifest["expected_sha256"] = hashlib.sha256(build_esp(manifest)).hexdigest()


def container(records, donor_id, form_id, edid, name, model):
	donor = next(record for record in records if int(record["form_id"], 16) == donor_id)
	record = deepcopy(donor)
	record["form_id"] = f"{form_id:08X}"
	record["editor_id"] = edid
	record["subrecords"] = [
		{"type": "EDID", "text": edid + "\0"},
		{"type": "OBND", "hex": struct.pack("<6h", *BOUNDS).hex()},
		{"type": "FULL", "text": name + "\0"},
		{"type": "MODL", "text": model + "\0"},
		next(deepcopy(entry) for entry in donor["subrecords"] if entry["type"] == "DATA"),
	]
	return record


def add_record(manifest):
	containers = next(group for group in manifest["groups"] if group["signature"] == "CONT")
	records = containers["records"]
	public = container(records, DONOR_ID, FORM_ID, EDID, NAME, MODEL)
	hulk = container(records, HULK_DONOR_ID, HULK_FORM_ID, HULK_EDID, HULK_NAME, HULK_MODEL)
	records[:] = [entry for entry in records if int(entry["form_id"], 16) not in (FORM_ID, HULK_FORM_ID)]
	records.append(public)
	records.append(hulk)
	records.sort(key=lambda entry: int(entry["form_id"], 16))
	refresh_metadata(manifest)


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	add_record(manifest)
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	print(f"{MANIFEST}: CONT {FORM_ID:08X} -> {EDID}, CONT {HULK_FORM_ID:08X} -> {HULK_EDID}")


if __name__ == "__main__":
	main()
