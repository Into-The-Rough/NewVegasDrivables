#!/usr/bin/env python3
"""Author the mega, corkscrew and landing stunt ramp statics.

usage: python3 tools/add_mega_ramps.py
run after tools/build_mega_ramps.py. writes the manifest, dist/New Vegas Drivables.esm and the deployed esp.
"""
import hashlib
import json
import math
import struct
from pathlib import Path

from make_esp import (build_esp, write_atomic, update_metadata, manifest_records, manifest_blob_records,
	DEFAULT_DIST, DEFAULT_DEPLOY)

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
REPORT = ROOT / "assets/work/mega-ramp/build_report.json"

RAMPS = (
	(0x01000C9B, "DrvMegaRamp", "Mega Stunt Ramp", "mega_ramp"),
	(0x01000C9C, "DrvMegaRampTwist", "Corkscrew Stunt Ramp", "mega_ramp_twist"),
	(0x01000C9D, "DrvMegaRampLanding", "Stunt Landing Ramp", "mega_ramp_landing"),
	(0x01000C9E, "DrvMegaTabletop", "Stunt Tabletop", "mega_tabletop"),
	(0x01011C5C, "DrvMegaRampRoll", "Barrel Roll Stunt Ramp", "mega_ramp_roll"),
	(0x01011C5D, "DrvMegaLoop", "Stunt Loop", "mega_loop"),
	(0x01011C5E, "DrvQuarterPipe", "Stunt Quarter Pipe", "quarter_pipe"),
	(0x01011C5F, "DrvQuarterPipeBig", "Big Stunt Quarter Pipe", "quarter_pipe_big"),
	(0x01011C60, "DrvMegaLoopBig", "Big Stunt Loop", "mega_loop_big"),
)


def bounds(entry):
	lo, hi = entry["bounds"]
	return [math.floor(v) for v in lo] + [math.ceil(v) for v in hi]


def record(form_id, edid, name, mesh, report):
	return {
		"signature": "STAT",
		"form_id": f"{form_id:08X}",
		"flags": "00000000",
		"revision": "00000000",
		"version": 15,
		"unknown": 0,
		"subrecords": [
			{"type": "EDID", "text": edid + "\0"},
			{"type": "OBND", "hex": struct.pack("<6h", *bounds(report[mesh])).hex()},
			{"type": "FULL", "text": name + "\0"},
			{"type": "MODL", "text": f"drivables\\{mesh}.nif\0"},
		],
		"editor_id": edid,
	}


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	report = json.loads(REPORT.read_text(encoding="utf-8"))
	statics = next(g["records"] for g in manifest["groups"] if g["signature"] == "STAT")
	ours = {form_id for form_id, *_ in RAMPS}
	taken = {int(r["form_id"], 16) for r in manifest_records(manifest)} - ours
	taken |= {form_id for _, form_id in manifest_blob_records(manifest)}
	if ours & taken:
		raise RuntimeError("a mega ramp form id is already used")
	statics[:] = [r for r in statics if int(r["form_id"], 16) not in ours]
	statics.extend(record(*ramp, report) for ramp in RAMPS)
	statics.sort(key=lambda r: int(r["form_id"], 16))
	update_metadata(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode())
	data = build_esp(manifest)
	write_atomic(DEFAULT_DIST, data)
	if DEFAULT_DEPLOY.parent.is_dir():
		write_atomic(DEFAULT_DEPLOY, data)
	print(", ".join(f"STAT {f:08X} {e}" for f, e, *_ in RAMPS)
		+ f", esp {len(data)} bytes {hashlib.sha256(data).hexdigest()[:12]}")


if __name__ == "__main__":
	main()
