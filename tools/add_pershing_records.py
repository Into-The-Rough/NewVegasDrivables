#!/usr/bin/env python3
"""Author the Pershing one-body container, its wreck and its main gun in the ESP manifest.

The main gun is the Vertibird missile pod clone again: a missile launcher whose
NNAM names the muzzle node, so the mounted-weapon fire path launches a missile
projectile from the barrel. The sibling-form rule keeps it in New Vegas Drivables.esm."""

import hashlib
import json
import struct
from copy import deepcopy
from pathlib import Path

from make_esp import build_esp, write_atomic, DEFAULT_DIST, DEFAULT_DEPLOY


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
FORM_ID = 0x01000C66
DONOR_ID = 0x01000AFE
EDID = "DrvPershing"
NAME = "M26 Pershing"
MODEL = "drivables\\pershing\\pershing_onebody.nif"
HULK_FORM_ID = 0x01000C67
HULK_DONOR_ID = 0x01000AFF
HULK_EDID = "DrvPershingHulk"
HULK_NAME = "M26 Pershing Wreck"
HULK_MODEL = "drivables\\pershing\\pershing_hulk.nif"
GUN_FORM_ID = 0x01000C68
GUN_DONOR_ID = 0x01000B4E
GUN_EDID = "DrvPershingCannon"
GUN_NAME = "90 mm Gun M3"
GUN_DAMAGE = 220
#actor space like the other one-body containers, y is the vehicle's length, the barrel included
BOUNDS = (-125, -227, 0, 122, 399, 283)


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


def cannon(records):
	donor = next(record for record in records if int(record["form_id"], 16) == GUN_DONOR_ID)
	record = deepcopy(donor)
	record["form_id"] = f"{GUN_FORM_ID:08X}"
	record["editor_id"] = GUN_EDID
	for entry in record["subrecords"]:
		if entry["type"] == "EDID":
			entry["text"] = GUN_EDID + "\0"
		elif entry["type"] == "FULL":
			entry["text"] = GUN_NAME + "\0"
		elif entry["type"] == "DATA":
			value, health, weight, damage, clip = struct.unpack("<iifhB", bytes.fromhex(entry["hex"]))
			entry["hex"] = struct.pack("<iifhB", value, health, weight, GUN_DAMAGE, clip).hex()
	return record


def add_records(manifest):
	containers = next(group for group in manifest["groups"] if group["signature"] == "CONT")
	records = containers["records"]
	public = container(records, DONOR_ID, FORM_ID, EDID, NAME, MODEL)
	hulk = container(records, HULK_DONOR_ID, HULK_FORM_ID, HULK_EDID, HULK_NAME, HULK_MODEL)
	records[:] = [entry for entry in records if int(entry["form_id"], 16) not in (FORM_ID, HULK_FORM_ID)]
	records.append(public)
	records.append(hulk)
	records.sort(key=lambda entry: int(entry["form_id"], 16))
	weapons = next(group for group in manifest["groups"] if group["signature"] == "WEAP")
	gun = cannon(weapons["records"])
	weapons["records"][:] = [entry for entry in weapons["records"] if int(entry["form_id"], 16) != GUN_FORM_ID]
	weapons["records"].append(gun)
	weapons["records"].sort(key=lambda entry: int(entry["form_id"], 16))
	refresh_metadata(manifest)


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	add_records(manifest)
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	data = build_esp(manifest)
	write_atomic(DEFAULT_DIST, data)
	if DEFAULT_DEPLOY.parent.is_dir():
		write_atomic(DEFAULT_DEPLOY, data)
	print(f"{MANIFEST}: CONT {FORM_ID:08X} -> {EDID}, CONT {HULK_FORM_ID:08X} -> {HULK_EDID}, "
		f"WEAP {GUN_FORM_ID:08X} -> {GUN_EDID}, esp {len(data)} bytes")


if __name__ == "__main__":
	main()
