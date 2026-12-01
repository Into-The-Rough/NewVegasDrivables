"""Add the tandem bicycle's container, its stoker's seat idle and its find under the 188 overpass without changing other content.

usage: python3 tools/add_tandem_bicycle_records.py
run after tools/build_tandem_bicycle.py. additive and idempotent, writes the manifest and dist/New Vegas Drivables.esm only.
"""
import json
import math
import struct
import sys
from copy import deepcopy
from pathlib import Path

from make_esp import blob_records, build_esp, manifest_records, update_metadata, write_atomic, DEFAULT_DIST

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
REPORT = ROOT / "mod/meshes/drivables/tandem/build_report.json"
#DrvRustyBicycle carries the cycle container DATA and the activation script, DrvPillionBodyIdle a passenger seat idle
CONTAINER_DONOR, IDLE_DONOR = 0x01000AE6, 0x01000B38
HULL = (0x01000E4C, "DrvTandemBicycle", "Tandem Bicycle", "drivables\\tandem\\tandem_onebody.nif")
IDLE = (0x01000E4D, "DrvTandemStokerIdle", "Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvTandemStoker.kf")
REF = (0x01000E4E, "Drv188TandemREF")
#on its side on the road under the southern span, east side, lowest render vertex a unit over the road statics
POSE = (30280.0, 30600.0, 5032.0, math.pi / 2, 0.0, 0.0)
WORLD_PERSISTENT_CELL = 0x000846EA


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


def idle(donor):
	form, edid, model = IDLE
	record = deepcopy(donor)
	record["form_id"] = f"{form:08X}"
	record["editor_id"] = edid
	assert [entry["type"] for entry in donor["subrecords"]] == ["EDID", "MODL", "ANAM", "DATA"]
	record["subrecords"][0] = {"type": "EDID", "text": edid + "\0"}
	record["subrecords"][1] = {"type": "MODL", "text": model + "\0"}
	return record


def add(manifest):
	existing = {int(r["form_id"], 16): r for r in manifest_records(manifest)}
	for form, edid, *_ in (HULL, IDLE, REF):
		taken = existing.get(form)
		if taken and taken.get("editor_id") != edid:
			raise SystemExit(f"form {form:08X} is taken by {taken.get('editor_id')}")
		for group in manifest["groups"]:
			for blob in group.get("blobs", []):
				assert all(found != form for _, found in blob_records((ROOT / blob["path"]).read_bytes())), blob["path"]
	low, high = json.loads(REPORT.read_text())["bounds"]
	bounds = [int(round(value)) for value in (*low, *high)]
	for signature, form, record in (("CONT", HULL[0], container(existing[CONTAINER_DONOR], bounds)),
			("IDLE", IDLE[0], idle(existing[IDLE_DONOR]))):
		records = next(g["records"] for g in manifest["groups"] if g["signature"] == signature)
		records[:] = [r for r in records if int(r["form_id"], 16) != form]
		records.append(record)
	persistent = existing[WORLD_PERSISTENT_CELL]["children"][0]["groups"][0]["records"]
	persistent[:] = [r for r in persistent if int(r["form_id"], 16) != REF[0]]
	persistent.append({"signature": "REFR", "form_id": f"{REF[0]:08X}", "editor_id": REF[1],
		"flags": "00000400", "revision": "00000000", "version": 15, "unknown": 0,
		"subrecords": [{"type": "EDID", "text": REF[1] + "\0"},
			{"type": "NAME", "hex": struct.pack("<I", HULL[0]).hex()},
			{"type": "DATA", "hex": struct.pack("<6f", *POSE).hex()}]})
	update_metadata(manifest)
	return bounds


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	assert build_esp(manifest) == DEFAULT_DIST.read_bytes(), "export the current ESP before adding records"
	bounds = add(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode())
	write_atomic(DEFAULT_DIST, build_esp(manifest))
	print(f"CONT {HULL[0]:08X} {HULL[1]} bounds {bounds}, IDLE {IDLE[0]:08X} {IDLE[1]}, REFR {REF[0]:08X} {REF[1]} at {POSE}")


if __name__ == "__main__":
	main()
