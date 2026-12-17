#!/usr/bin/env python3
"""Author the wearable wingsuit backpack ARMO record (DrvWingsuit, 0x01000E77) in New Vegas Drivables.esm.

usage: python3 tools/add_wingsuit_records.py
"""
import json
import struct
from pathlib import Path

from make_esp import (
	DEFAULT_DEPLOY,
	DEFAULT_DIST,
	build_esp,
	manifest_blob_records,
	manifest_records,
	update_metadata,
	write_atomic,
)

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
REPORT = ROOT / "assets/work/wingsuit/build_report.json"

WINGSUIT_FORM = 0x01000E77
WINGSUIT_EDID = "DrvWingsuit"
WINGSUIT_NAME = "Wingsuit Pack"
WORN_MODEL = "drivables\\wingsuit\\wingsuit_pack.nif"
WORLD_MODEL = "drivables\\clutter\\wingsuit_pack.nif"
ICON_PATH = "drivables\\interface\\icons\\wingsuit.dds"

#vanilla FNV cloth/armor pickup & drop sound FormIDs
PICKUP_SOUND = 0x0001954D
DROP_SOUND = 0x0001954E


def make_armo_record(bounds):
	return {
		"signature": "ARMO",
		"flags": "00000000",
		"form_id": f"{WINGSUIT_FORM:08X}",
		"revision": "00000000",
		"version": 15,
		"unknown": 0,
		"editor_id": WINGSUIT_EDID,
		"subrecords": [
			{"type": "EDID", "text": WINGSUIT_EDID + "\0"},
			{"type": "OBND", "hex": struct.pack("<6h", *bounds).hex()},
			{"type": "FULL", "text": WINGSUIT_NAME + "\0"},
			#BMDT: bipedFlags = 1<<7 (kSlot_Backpack = 0x80), generalFlags = 0 (playable, non-PA)
			{"type": "BMDT", "hex": struct.pack("<IBBBB", 0x00000080, 0, 0, 0, 0).hex()},
			{"type": "MODL", "text": WORN_MODEL + "\0"},
			{"type": "MOD2", "text": WORLD_MODEL + "\0"},
			{"type": "ICON", "text": ICON_PATH + "\0"},
			{"type": "MOD3", "text": WORN_MODEL + "\0"},
			{"type": "MOD4", "text": WORLD_MODEL + "\0"},
			{"type": "ICO2", "text": ICON_PATH + "\0"},
			{"type": "ETYP", "hex": struct.pack("<i", 7).hex()},
			{"type": "YNAM", "hex": struct.pack("<I", PICKUP_SOUND).hex()},
			{"type": "ZNAM", "hex": struct.pack("<I", DROP_SOUND).hex()},
			#DATA: value=5000 caps, health=150, weight=5.0 lbs
			{"type": "DATA", "hex": struct.pack("<iif", 5000, 150, 5.0).hex()},
			#DNAM: AR=0, flags=0, DT=1.0, unknown=0
			{"type": "DNAM", "hex": struct.pack("<HHfI", 0, 0, 1.0, 0).hex()},
			{"type": "BNAM", "hex": struct.pack("<I", 0).hex()},
		],
	}


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	assert build_esp(manifest) == DEFAULT_DIST.read_bytes(), "export the current ESM before adding records"
	existing = {int(r["form_id"], 16): r.get("editor_id") for r in manifest_records(manifest)}
	blobs = {form for _, form in manifest_blob_records(manifest)}
	assert WINGSUIT_FORM not in blobs, f"form {WINGSUIT_FORM:08X} is in blob records"
	if WINGSUIT_FORM in existing and existing[WINGSUIT_FORM] != WINGSUIT_EDID:
		raise SystemExit(f"form {WINGSUIT_FORM:08X} is taken by {existing[WINGSUIT_FORM]}")

	report = json.loads(REPORT.read_text())
	bounds = [int(round(v)) for v in report["pack_go_min"]] + [int(round(v)) for v in report["pack_go_max"]]

	armo_group = next((g for g in manifest["groups"] if g.get("signature") == "ARMO"), None)
	if armo_group is None:
		armo_group = {
			"signature": "ARMO",
			"header_hex": (b"ARMO" + struct.pack("<III", 0, 0, 0)).hex(),
			"records": [],
		}
		#insert right before CONT (standard FalloutNV.esm top-level group order)
		cont_idx = next((i for i, g in enumerate(manifest["groups"]) if g.get("signature") == "CONT"), len(manifest["groups"]))
		manifest["groups"].insert(cont_idx, armo_group)

	armo_group["records"] = [r for r in armo_group["records"] if int(r["form_id"], 16) != WINGSUIT_FORM]
	armo_group["records"].append(make_armo_record(bounds))

	update_metadata(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode())
	data = build_esp(manifest)
	write_atomic(DEFAULT_DIST, data)
	if DEFAULT_DEPLOY.parent.is_dir():
		write_atomic(DEFAULT_DEPLOY, data)
	print(f"authored ARMO {WINGSUIT_EDID} ({WINGSUIT_FORM:08X}) in {DEFAULT_DIST}")


if __name__ == "__main__":
	main()
