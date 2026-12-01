#!/usr/bin/env python3
"""Author the fire engine's records as clones of the Flatbed's: body part data, container, wreck and doors.
The parked proxy container is patched into the built plugin by add_parked_proxy_records.py."""
import json
import struct
from copy import deepcopy
from pathlib import Path

from make_esp import build_esp, update_metadata, write_atomic, DEFAULT_DIST, DEFAULT_DEPLOY

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
REPORT = ROOT / "assets/work/truck_fire/build_report.json"
#actor space like the other one-body containers, y is the vehicle's length
CLONES = (
	("BPTD", 0x01000AFD, 0x01000CFB, "DrvTruckFireBodyPartData", None, "drivables\\truck_fire\\skeleton.nif"),
	("CONT", 0x01000AFE, 0x01000CFC, "DrvTruckFire", "Fire Engine", "drivables\\truck_fire\\truck_fire_onebody.nif"),
	("CONT", 0x01000AFF, 0x01000CFD, "DrvTruckFireHulk", "Wrecked Fire Engine", "drivables\\truck_fire\\truck_fire_hulk.nif"),
	("MSTT", 0x01000B41, 0x01000D16, "DrvTruckFireDoorLeft", None, "drivables\\truck_fire\\truck_fire_door_left.nif"),
	("MSTT", 0x01000B42, 0x01000D17, "DrvTruckFireDoorRight", None, "drivables\\truck_fire\\truck_fire_door_right.nif"),
)


def walk_records(group):
	for record in group["records"]:
		yield record
		for child in record.get("children", []):
			yield from walk_records(child)
	for child in group.get("groups", []):
		yield from walk_records(child)


def bounds():
	report = json.loads(REPORT.read_text(encoding="utf-8"))
	low, high = report["game_bounds"]["minimum"], report["game_bounds"]["maximum"]
	return struct.pack("<6h", round(low[1]), round(low[0]), round(low[2]), round(high[1]), round(high[0]), round(high[2]))


def clone(records, donor_id, form_id, edid, name, model, obnd):
	donor = next(record for record in records if int(record["form_id"], 16) == donor_id)
	record = deepcopy(donor)
	record["form_id"] = f"{form_id:08X}"
	record["editor_id"] = edid
	for entry in record["subrecords"]:
		if entry["type"] == "EDID":
			entry["text"] = edid + "\0"
		elif entry["type"] == "FULL" and name:
			entry["text"] = name + "\0"
		elif entry["type"] == "MODL":
			entry["text"] = model + "\0"
		elif entry["type"] == "OBND" and obnd and donor["signature"] == "CONT":
			entry["hex"] = obnd.hex()
	return record


def add_records(manifest):
	obnd = bounds()
	for signature, donor_id, form_id, edid, name, model in CLONES:
		group = next(group for group in manifest["groups"] if group["signature"] == signature)
		records = group["records"]
		record = clone(records, donor_id, form_id, edid, name, model, obnd)
		records[:] = [entry for entry in records if int(entry["form_id"], 16) != form_id]
		records.append(record)
		records.sort(key=lambda entry: int(entry["form_id"], 16))
	update_metadata(manifest)


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	add_records(manifest)
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	data = build_esp(manifest)
	write_atomic(DEFAULT_DIST, data)
	if DEFAULT_DEPLOY.parent.is_dir():
		write_atomic(DEFAULT_DEPLOY, data)
	print(f"{MANIFEST}: {len(CLONES)} fire engine records, esp {len(data)} bytes")


if __name__ == "__main__":
	main()
