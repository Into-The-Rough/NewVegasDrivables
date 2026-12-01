"""Add the hovercraft, its wreck and the free Fisherman's Pride berth without changing other content.

usage: python3 tools/add_hovercraft_records.py
run after tools/build_hovercraft.py, then tools/add_vehicle_activation_script.py. additive and idempotent,
writes the manifest and dist/New Vegas Drivables.esm only.
"""
import json
import struct
from copy import deepcopy
from pathlib import Path

from make_esp import build_esp, manifest_records, update_metadata, write_atomic, DEFAULT_DIST

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
REPORT = ROOT / "mod/meshes/drivables/hovercraft/build_report.json"
#DrvBoat02 carries the boat container DATA
DONOR = 0x01000C14
HULL = (0x01000E48, "DrvHovercraft", "Hovercraft", "drivables\\hovercraft\\hovercraft_onebody.nif")
WRECK = (0x01000E49, "DrvHovercraftHulk", "Hovercraft Wreck", "drivables\\hovercraft\\hovercraft_hulk.nif")
REF = (0x01000E4A, "DrvFishermansHovercraftREF")
#east of the Fisherman's Pride dock, bow out to the lake, waterline on the 2600 surface
POSE = (52106.0, 63654.0, 2532.0, 0.0, 0.0, 1.8308)
WORLD_PERSISTENT_CELL = 0x000846EA


def container(donor, spec, bounds):
	form, edid, name, model = spec
	record = deepcopy(donor)
	record["form_id"] = f"{form:08X}"
	record["editor_id"] = edid
	record["subrecords"] = [
		{"type": "EDID", "text": edid + "\0"},
		{"type": "OBND", "hex": struct.pack("<6h", *bounds).hex()},
		{"type": "FULL", "text": name + "\0"},
		{"type": "MODL", "text": model + "\0"},
		next(deepcopy(entry) for entry in donor["subrecords"] if entry["type"] == "DATA"),
	]
	return record


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	assert build_esp(manifest) == DEFAULT_DIST.read_bytes(), "export the current ESP before adding records"
	records = list(manifest_records(manifest))
	existing = {int(r["form_id"], 16): r for r in records}
	for form, edid in ((HULL[0], HULL[1]), (WRECK[0], WRECK[1]), REF):
		if form in existing and existing[form].get("editor_id") != edid:
			raise SystemExit(f"form {form:08X} is taken by {existing[form].get('editor_id')}")
	bounds = json.loads(REPORT.read_text())["bounds"]
	containers = next(g["records"] for g in manifest["groups"] if g["signature"] == "CONT")
	containers[:] = [r for r in containers if int(r["form_id"], 16) not in (HULL[0], WRECK[0])]
	containers += [container(existing[DONOR], HULL, bounds), container(existing[DONOR], WRECK, bounds)]
	persistent = existing[WORLD_PERSISTENT_CELL]["children"][0]["groups"][0]["records"]
	persistent[:] = [r for r in persistent if int(r["form_id"], 16) != REF[0]]
	persistent.append({"signature": "REFR", "form_id": f"{REF[0]:08X}", "editor_id": REF[1],
		"flags": "00000400", "revision": "00000000", "version": 15, "unknown": 0,
		"subrecords": [{"type": "EDID", "text": REF[1] + "\0"},
			{"type": "NAME", "hex": struct.pack("<I", HULL[0]).hex()},
			{"type": "DATA", "hex": struct.pack("<6f", *POSE).hex()}]})
	update_metadata(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode())
	write_atomic(DEFAULT_DIST, build_esp(manifest))
	print(f"CONT {HULL[0]:08X} {HULL[1]}, CONT {WRECK[0]:08X} {WRECK[1]}, REFR {REF[0]:08X} {REF[1]} at {POSE}")


if __name__ == "__main__":
	main()
