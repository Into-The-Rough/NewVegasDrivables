"""Add the BMX bike's container record without changing other content.

usage: python3 tools/add_bmx_bike_records.py, then python3 tools/add_arena_loans.py to stand it in the skatepark
run after tools/build_bmx_bike.py. additive and idempotent, writes the manifest and dist/New Vegas Drivables.esm only.
"""
import json
import struct
from copy import deepcopy
from pathlib import Path

from make_esp import blob_records, build_esp, manifest_records, update_metadata, write_atomic, DEFAULT_DIST

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
REPORT = ROOT / "mod/meshes/drivables/bmx/build_report.json"
#DrvRustyBicycle carries the cycle container DATA and the activation script
DONOR = 0x01000AE6
HULL = (0x01000E4B, "DrvBmxBike", "BMX Bike", "drivables\\bmx\\bmx_onebody.nif")


def container(donor, bounds):
	form, edid, name, model = HULL
	record = deepcopy(donor)
	record["form_id"] = f"{form:08X}"
	record["editor_id"] = edid
	kept = {entry["type"]: deepcopy(entry) for entry in donor["subrecords"] if entry["type"] in ("SCRI", "DATA")}
	record["subrecords"] = [
		{"type": "EDID", "text": edid + "\0"},
		{"type": "OBND", "hex": struct.pack("<6h", *bounds).hex()},
		{"type": "FULL", "text": name + "\0"},
		{"type": "MODL", "text": model + "\0"},
		kept["SCRI"],
		kept["DATA"],
	]
	return record


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	assert build_esp(manifest) == DEFAULT_DIST.read_bytes(), "export the current ESP before adding records"
	existing = {int(r["form_id"], 16): r for r in manifest_records(manifest)}
	taken = existing.get(HULL[0])
	if taken and taken.get("editor_id") != HULL[1]:
		raise SystemExit(f"form {HULL[0]:08X} is taken by {taken.get('editor_id')}")
	for group in manifest["groups"]:
		for blob in group.get("blobs", []):
			assert all(form != HULL[0] for _, form in blob_records((ROOT / blob["path"]).read_bytes())), blob["path"]
	low, high = json.loads(REPORT.read_text())["bounds"]
	bounds = [int(round(value)) for value in (*low, *high)]
	containers = next(g["records"] for g in manifest["groups"] if g["signature"] == "CONT")
	containers[:] = [r for r in containers if int(r["form_id"], 16) != HULL[0]]
	containers.append(container(existing[DONOR], bounds))
	update_metadata(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode())
	write_atomic(DEFAULT_DIST, build_esp(manifest))
	print(f"CONT {HULL[0]:08X} {HULL[1]} bounds {bounds}")


if __name__ == "__main__":
	main()
