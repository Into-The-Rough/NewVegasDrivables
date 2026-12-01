"""Add the warm light a horse lantern casts beside the headlight it is cloned from. Safe to rerun, the record is rebuilt in place."""
import copy
import json
import struct
from pathlib import Path

from make_esp import build_esp, manifest_blob_records, manifest_records, update_metadata, write_atomic

ROOT = Path(__file__).resolve().parents[1]
TEMPLATE = 0x01000ADD
LIGHT = 0x01000E0C
LIGHT_ID = "DrvLanternLight"
#units the light reaches and its flame colour
RADIUS = 448
COLOUR = (255, 176, 96)


def owner(group, record):
	if record in group["records"]:
		return group["records"]
	nested = [child for item in group["records"] for child in item.get("children", [])] + group.get("groups", [])
	for child in nested:
		found = owner(child, record)
		if found is not None:
			return found
	return None


def apply(manifest):
	records = {int(r["form_id"], 16): r for r in manifest_records(manifest)}
	assert LIGHT not in {fid for _, fid in manifest_blob_records(manifest)}
	template = records[TEMPLATE]
	target = next(found for group in manifest["groups"] if (found := owner(group, template)) is not None)
	record = copy.deepcopy(template)
	record["form_id"] = f"{LIGHT:08X}"
	record["editor_id"] = LIGHT_ID
	for sub in record["subrecords"]:
		if sub["type"] == "EDID":
			sub["text"] = LIGHT_ID + "\0"
		elif sub["type"] == "DATA":
			data = bytearray.fromhex(sub["hex"])
			assert len(data) == 32
			#light data: time, radius, colour as rgba bytes, flags, falloff, fov, value, weight
			struct.pack_into("<I4B", data, 4, RADIUS, *COLOUR, 0)
			sub["hex"] = data.hex()
	old = records.get(LIGHT)
	if old:
		assert old.get("editor_id") == LIGHT_ID and old in target, f"occupied {LIGHT:08X}"
		target[target.index(old)] = record
	else:
		target.append(record)
	update_metadata(manifest)


if __name__ == "__main__":
	path = ROOT / "tools/esp_manifest.json"
	manifest = json.loads(path.read_text())
	apply(manifest)
	write_atomic(path, (json.dumps(manifest, indent="\t") + "\n").encode())
	write_atomic(ROOT / "dist/New Vegas Drivables.esm", build_esp(manifest))
	print(f"Added {LIGHT_ID} {LIGHT & 0xFFFFFF:06X}; no deployment.")
