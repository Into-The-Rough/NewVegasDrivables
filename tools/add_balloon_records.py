#!/usr/bin/env python3
"""Author the hot air balloon's one-body container and its wreck.

usage: python3 tools/add_balloon_records.py
run after tools/build_balloon.py. writes the manifest, dist/New Vegas Drivables.esm and the deployed esp.
no world placement: the balloon is spawned from the F10 garage.
"""
import json
import struct
from copy import deepcopy
from pathlib import Path

from make_esp import build_esp, write_atomic, manifest_records, update_metadata, DEFAULT_DIST, DEFAULT_DEPLOY

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
REPORT = ROOT / "mod/meshes/drivables/balloon/build_report.json"
#the alien craft's container record carries the one-body container DATA
DONOR = 0x01000C6A
BALLOON = (0x01000DC0, "DrvBalloon", "Observation Balloon", "drivables\\balloon\\balloon_onebody.nif")
WRECK = (0x01000DC1, "DrvBalloonWreck", "Downed Observation Balloon", "drivables\\balloon\\balloon_wreck.nif")


def container(records, spec, bounds):
	form, edid, name, model = spec
	donor = next(r for r in records if int(r["form_id"], 16) == DONOR)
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
	existing = {int(r["form_id"], 16): r.get("editor_id") for r in manifest_records(manifest)}
	for form, edid, _, _ in (BALLOON, WRECK):
		if form in existing and existing[form] != edid:
			raise SystemExit(f"form {form:08X} is taken by {existing[form]}")
	report = json.loads(REPORT.read_text())
	bounds = report["bounds"]
	wreck_bounds = [bounds[0] - 1400, bounds[1], 0, bounds[3] - 600, bounds[4], 120]
	containers = next(g["records"] for g in manifest["groups"] if g["signature"] == "CONT")
	ours = (BALLOON[0], WRECK[0])
	containers[:] = [r for r in containers if int(r["form_id"], 16) not in ours]
	containers += [container(containers, BALLOON, bounds), container(containers, WRECK, wreck_bounds)]
	update_metadata(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode())
	data = build_esp(manifest)
	write_atomic(DEFAULT_DIST, data)
	if DEFAULT_DEPLOY.parent.is_dir():
		write_atomic(DEFAULT_DEPLOY, data)
	print(f"CONT {BALLOON[0]:08X} {BALLOON[1]}, CONT {WRECK[0]:08X} {WRECK[1]}")


if __name__ == "__main__":
	main()
