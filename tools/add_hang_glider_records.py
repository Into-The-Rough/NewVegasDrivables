#!/usr/bin/env python3
"""Author the hang glider's one-body container, faction liveries, wreck and carryable pack MISC item.

usage: python3 tools/add_hang_glider_records.py
run after tools/build_hang_glider.py. updates tools/esp_manifest.json, dist/New Vegas Drivables.esm and the deployed esm.
"""
import json
import struct
from copy import deepcopy
from pathlib import Path

from make_esp import build_esp, write_atomic, manifest_records, manifest_blob_records, update_metadata, DEFAULT_DIST, DEFAULT_DEPLOY

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
REPORT = ROOT / "mod/meshes/drivables/hang_glider/build_report.json"

CONT_DONOR = 0x01000C6A
MISC_DONOR = 0x01000AE2
IDLE_DONOR = 0x01000C3E

PILOT_IDLE = (
	0x01000E76,
	"DrvHangGliderPilotIdle",
	"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvHangGliderPilot.kf",
)

CONTAINERS = (
	(0x01000E70, "DrvHangGlider", "Hang Glider", "drivables\\hang_glider\\hang_glider_onebody.nif", False),
	(0x01000E71, "DrvHangGliderWreck", "Wrecked Hang Glider", "drivables\\hang_glider\\hang_glider_wreck.nif", True),
	(0x01000E72, "DrvHangGliderNCR", "NCR Hang Glider", "drivables\\hang_glider\\hang_glider_ncr.nif", False),
	(0x01000E73, "DrvHangGliderLegion", "Legion Hang Glider", "drivables\\hang_glider\\hang_glider_legion.nif", False),
	(0x01000E74, "DrvHangGliderBrotherhood", "Brotherhood Hang Glider", "drivables\\hang_glider\\hang_glider_brotherhood.nif", False),
)
PACK_ITEM = (
	0x01000E75,
	"DrvHangGliderPack",
	"Packed Hang Glider",
	"drivables\\clutter\\hang_glider.nif",
	"drivables\\interface\\icons\\hang_glider.dds",
	2500,
	16.0,
)


def make_container(records, spec, bounds):
	form, edid, name, model, _ = spec
	donor = next(r for r in records if int(r["form_id"], 16) == CONT_DONOR)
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


def make_pack(misc_records):
	form, edid, name, model, icon, value, weight = PACK_ITEM
	donor = next(r for r in misc_records if int(r["form_id"], 16) == MISC_DONOR)
	record = deepcopy(donor)
	record["form_id"] = f"{form:08X}"
	record["editor_id"] = edid
	bounds = (-83, -12, 0, 83, 14, 22)
	record["subrecords"] = [
		{"type": "EDID", "text": edid + "\0"},
		{"type": "OBND", "hex": struct.pack("<6h", *bounds).hex()},
		{"type": "FULL", "text": name + "\0"},
		{"type": "MODL", "text": model + "\0"},
		{"type": "ICON", "text": icon + "\0"},
		{"type": "DATA", "hex": struct.pack("<If", value, weight).hex()},
	]
	return record


def make_idle(idle_records):
	form, edid, model = PILOT_IDLE
	donor = next(r for r in idle_records if int(r["form_id"], 16) == IDLE_DONOR)
	record = deepcopy(donor)
	record["form_id"] = f"{form:08X}"
	record["editor_id"] = edid
	record["subrecords"] = [
		{"type": "EDID", "text": edid + "\0"},
		{"type": "MODL", "text": model + "\0"},
		*(deepcopy(s) for s in donor["subrecords"] if s["type"] not in ("EDID", "MODL")),
	]
	return record


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	assert build_esp(manifest) == DEFAULT_DIST.read_bytes(), "export the current ESM before adding records"
	existing = {int(r["form_id"], 16): r.get("editor_id") for r in manifest_records(manifest)}
	blobs = {form for _, form in manifest_blob_records(manifest)}
	all_specs = [(s[0], s[1]) for s in CONTAINERS] + [(PACK_ITEM[0], PACK_ITEM[1]), (PILOT_IDLE[0], PILOT_IDLE[1])]
	for form, edid in all_specs:
		assert form not in blobs, f"form {form:08X} is in blob records"
		if form in existing and existing[form] != edid:
			raise SystemExit(f"form {form:08X} is taken by {existing[form]}")

	report = json.loads(REPORT.read_text())
	bmin = [int(round(v)) for v in report["bounds_min"]]
	bmax = [int(round(v)) for v in report["bounds_max"]]
	bounds = bmin + bmax
	wreck_bounds = [bmin[0] - 20, bmin[1], 0, bmax[0], bmax[1], 95]

	containers = next(g["records"] for g in manifest["groups"] if g["signature"] == "CONT")
	our_conts = {s[0] for s in CONTAINERS}
	containers[:] = [r for r in containers if int(r["form_id"], 16) not in our_conts]
	for spec in CONTAINERS:
		containers.append(make_container(containers, spec, wreck_bounds if spec[4] else bounds))

	miscs = next(g["records"] for g in manifest["groups"] if g["signature"] == "MISC")
	miscs[:] = [r for r in miscs if int(r["form_id"], 16) != PACK_ITEM[0]]
	miscs.append(make_pack(miscs))

	idles = next(g["records"] for g in manifest["groups"] if g["signature"] == "IDLE")
	idles[:] = [r for r in idles if int(r["form_id"], 16) != PILOT_IDLE[0]]
	idles.append(make_idle(idles))

	update_metadata(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode())
	data = build_esp(manifest)
	write_atomic(DEFAULT_DIST, data)
	if DEFAULT_DEPLOY.parent.is_dir():
		write_atomic(DEFAULT_DEPLOY, data)
	print("authored hang glider CONTs (000E70..000E74), MISC pack (000E75) and IDLE (000E76)")


if __name__ == "__main__":
	main()
