#!/usr/bin/env python3
"""Author the Thunderdome set piece statics: the air hoop, ring of fire, fly-through hangar, fire gate, the balloon key pole and target, the knife edge's towers, the race pylons, light masts, windsock, floor paint and name boards.

usage: python3 tools/add_stunt_set_pieces.py
run after tools/build_stunt_set_piece_assets.sh. writes the manifest, dist/New Vegas Drivables.esm and the deployed esp.
"""
import hashlib
import json
import math
import struct
from pathlib import Path

from make_esp import build_esp, write_atomic, update_metadata, manifest_records, manifest_blob_records, deploy, DEFAULT_DIST

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
REPORT = ROOT / "assets/work/stunt-set-pieces/build_report.json"

PIECES = (
	(0x01011C65, "DrvStuntHoop", "Stunt Hoop", "stunt_hoop"),
	(0x01011C66, "DrvStuntRingOfFire", "Ring of Fire", "stunt_ring_of_fire"),
	(0x01011C67, "DrvStuntHangar", "Stunt Hangar", "stunt_hangar"),
	(0x01011C68, "DrvStuntFireGate", "Fire Gate", "stunt_fire_gate"),
	(0x01000DC5, "DrvStuntKeyPole", "Key Pole", "stunt_key_pole"),
	(0x01000DC6, "DrvStuntTarget", "Balloon Target", "stunt_target"),
	(0x01000DE7, "DrvStuntKnifeTower", "Knife Edge Tower", "stunt_knife_tower"),
	(0x01000DE8, "DrvStuntPylon", "Race Pylon", "stunt_pylon"),
	(0x01000DE9, "DrvStuntLightMast", "Light Mast", "stunt_light_mast"),
	(0x01000DEA, "DrvStuntWindsock", "Windsock", "stunt_windsock"),
	(0x01000DEB, "DrvStuntLaneLine", "Lane Line", "stunt_lane_line"),
	(0x01000DEC, "DrvStuntStartLine", "Start Line", "stunt_start_line"),
	(0x01000DED, "DrvStuntBoard", "Arena Board", "stunt_board"),
	(0x01000E13, "DrvStuntRumbleRipples", "Rumble Strip", "stunt_rumble_ripples"),
	(0x01000E14, "DrvStuntRumbleHumps", "Rumble Strip", "stunt_rumble_humps"),
	(0x01000E15, "DrvStuntRumbleStagger", "Rumble Strip", "stunt_rumble_stagger"),
	(0x01000E16, "DrvStuntRumbleRollers", "Rumble Strip", "stunt_rumble_rollers"),
) + tuple((0x01000DEE + index, f"DrvStuntSign{index + 1:02d}", "Name Board", f"stunt_sign_{index + 1:02d}") for index in range(15))


#the arena's light, hung off every light mast by the world: warm white, 2200 units, strength 1. the world generator
#carries a stand-in with the same numbers under the same editor id
LIGHT = (0x01000DFD, "DrvArenaLight", 2200, (228, 222, 175), 1.0)


def light_record():
	form_id, edid, reach, colour, fade = LIGHT
	return {
		"signature": "LIGH",
		"form_id": f"{form_id:08X}",
		"flags": "00000000",
		"revision": "00000000",
		"version": 15,
		"unknown": 0,
		"subrecords": [
			{"type": "EDID", "text": edid + "\0"},
			{"type": "OBND", "hex": "00" * 12},
			{"type": "DATA", "hex": struct.pack("<iI4BIffIf", -1, reach, *colour, 0, 0, 1.0, 90.0, 0, 0.0).hex()},
			{"type": "FNAM", "hex": struct.pack("<f", fade).hex()},
		],
		"editor_id": edid,
	}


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
			{"type": "MODL", "text": f"drivables\\stunts\\{mesh}.nif\0"},
		],
		"editor_id": edid,
	}


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	report = json.loads(REPORT.read_text(encoding="utf-8"))
	statics = next(g["records"] for g in manifest["groups"] if g["signature"] == "STAT")
	ours = {form_id for form_id, *_ in PIECES} | {LIGHT[0]}
	taken = {int(r["form_id"], 16) for r in manifest_records(manifest)} - ours
	taken |= {form_id for _, form_id in manifest_blob_records(manifest)}
	if ours & taken:
		raise RuntimeError("a set piece form id is already used")
	edids = {r.get("editor_id") for r in manifest_records(manifest) if int(r["form_id"], 16) not in ours}
	if edids & ({edid for _, edid, *_ in PIECES} | {LIGHT[1]}):
		raise RuntimeError("a set piece editor id is already used")
	statics[:] = [r for r in statics if int(r["form_id"], 16) not in ours]
	statics.extend(record(*piece, report) for piece in PIECES)
	statics.sort(key=lambda r: int(r["form_id"], 16))
	lights = next(g["records"] for g in manifest["groups"] if g["signature"] == "LIGH")
	lights[:] = [r for r in lights if int(r["form_id"], 16) != LIGHT[0]] + [light_record()]
	lights.sort(key=lambda r: int(r["form_id"], 16))
	update_metadata(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode())
	data = build_esp(manifest)
	write_atomic(DEFAULT_DIST, data)
	deploy(data)
	print(", ".join(f"STAT {f:08X} {e}" for f, e, *_ in PIECES)
		+ f", esp {len(data)} bytes {hashlib.sha256(data).hexdigest()[:12]}")


if __name__ == "__main__":
	main()
