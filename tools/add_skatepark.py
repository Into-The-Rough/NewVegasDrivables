#!/usr/bin/env python3
"""Author the Thunderdome skatepark statics: the slab and the kit's quarter pipes, roll-in, stair set, funbox, rails and bench.

usage: python3 tools/add_skatepark.py
run after tools/build_skatepark_assets.sh. writes the manifest, dist/New Vegas Drivables.esm and the deployed esp.
"""
import hashlib
import json
import math
import struct
from pathlib import Path

from make_esp import build_esp, write_atomic, update_metadata, manifest_records, manifest_blob_records, deploy, DEFAULT_DIST

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
REPORT = ROOT / "assets/work/skatepark/build_report.json"

PIECES = (
	(0x01000DD9, "DrvSkateparkSlab", "Skatepark Slab", "skatepark_slab"),
	(0x01000DDA, "DrvSkateparkQuarterWide", "Wide Quarter Pipe", "skatepark_quarter_wide"),
	(0x01000DDB, "DrvSkateparkQuarter", "Quarter Pipe", "skatepark_quarter"),
	(0x01000DDC, "DrvSkateparkRollIn", "Roll-in", "skatepark_rollin"),
	(0x01000DDD, "DrvSkateparkStairs", "Stair Set", "skatepark_stairs"),
	(0x01000DDE, "DrvSkateparkFunbox", "Funbox", "skatepark_funbox"),
	(0x01000DDF, "DrvSkateparkRail", "Flat Rail", "skatepark_rail"),
	(0x01000DE0, "DrvSkateparkBench", "Bench", "skatepark_bench"),
	(0x01000DE2, "DrvSkateparkRailLow", "Low Rail", "skatepark_rail_low"),
	(0x01000DE3, "DrvSkateparkRailGapNear", "Gap Rail", "skatepark_rail_gap_near"),
	(0x01000DE4, "DrvSkateparkRailGapFar", "Gap Rail", "skatepark_rail_gap_far"),
	(0x01000DE5, "DrvSkateparkRailHigh", "High Rail", "skatepark_rail_high"),
	(0x01000DE6, "DrvSkateparkRailCross", "Cross Rail", "skatepark_rail_cross"),
	(0x01000DFE, "DrvSkateparkRailLong", "Long Rail", "skatepark_rail_long"),
	(0x01000DFF, "DrvSkateparkLedge", "Ledge", "skatepark_ledge"),
	(0x01000E00, "DrvSkateparkRailMidLong", "Long Rail", "skatepark_rail_mid_long"),
	(0x01000E01, "DrvSkateparkRailHighLong", "Long High Rail", "skatepark_rail_high_long"),
	(0x01000E02, "DrvSkateparkQuarterEast", "Wide Quarter Pipe", "skatepark_quarter_east"),
	(0x01000E03, "DrvSkateparkHalfWest", "Half Pipe", "skatepark_half_west"),
	(0x01000E04, "DrvSkateparkHalfEast", "Half Pipe", "skatepark_half_east"),
	(0x01000E05, "DrvSkateparkRailRun", "Long Rail", "skatepark_rail_run"),
	(0x01000E06, "DrvSkateparkSpine", "Spine", "skatepark_spine"),
	(0x01000E07, "DrvSkateparkQuarterSouth", "Wide Quarter Pipe", "skatepark_quarter_south"),
)


def record(form_id, edid, name, mesh, report):
	lo, hi = report[mesh]["bounds"]
	bounds = [math.floor(v) for v in lo] + [math.ceil(v) for v in hi]
	return {
		"signature": "STAT",
		"form_id": f"{form_id:08X}",
		"flags": "00000000",
		"revision": "00000000",
		"version": 15,
		"unknown": 0,
		"subrecords": [
			{"type": "EDID", "text": edid + "\0"},
			{"type": "OBND", "hex": struct.pack("<6h", *bounds).hex()},
			{"type": "FULL", "text": name + "\0"},
			{"type": "MODL", "text": f"drivables\\skatepark\\{mesh}.nif\0"},
		],
		"editor_id": edid,
	}


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	report = json.loads(REPORT.read_text(encoding="utf-8"))
	statics = next(g["records"] for g in manifest["groups"] if g["signature"] == "STAT")
	ours = {form_id for form_id, *_ in PIECES}
	taken = {int(r["form_id"], 16) for r in manifest_records(manifest)} - ours
	taken |= {form_id for _, form_id in manifest_blob_records(manifest)}
	if ours & taken:
		raise RuntimeError("a skatepark form id is already used")
	edids = {r.get("editor_id") for r in manifest_records(manifest) if int(r["form_id"], 16) not in ours}
	if edids & {edid for _, edid, *_ in PIECES}:
		raise RuntimeError("a skatepark editor id is already used")
	statics[:] = [r for r in statics if int(r["form_id"], 16) not in ours]
	statics.extend(record(*piece, report) for piece in PIECES)
	statics.sort(key=lambda r: int(r["form_id"], 16))
	update_metadata(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode())
	data = build_esp(manifest)
	write_atomic(DEFAULT_DIST, data)
	deploy(data)
	print(", ".join(f"STAT {f:08X} {e}" for f, e, *_ in PIECES)
		+ f", esp {len(data)} bytes {hashlib.sha256(data).hexdigest()[:12]}")


if __name__ == "__main__":
	main()
