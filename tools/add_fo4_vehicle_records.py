#!/usr/bin/env python3

import argparse
import json
import math
import os
import struct
import sys
from copy import deepcopy
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

from build_vehicle_onebody import load, scene_metrics
from make_esp import build_esp, manifest_records, update_metadata, write_atomic, DEFAULT_DIST


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
VEHICLES = (
	(0x01000C6F, 0x01000C66, "DrvCommonwealthTank", "Commonwealth Tank",
		"drivables\\fo4-tank\\fo4_tank_onebody.nif"),
	(0x01000C70, 0x01000C67, "DrvCommonwealthTankHulk", "Commonwealth Tank Wreck",
		"drivables\\fo4-tank\\fo4_tank_hulk.nif"),
	(0x01000C72, 0x01000C66, "DrvMarineAPC", "LVTP-8A Marine APC",
		"drivables\\marine-apc\\marine_apc_onebody.nif"),
	(0x01000C73, 0x01000C67, "DrvMarineAPCHulk", "LVTP-8A Marine APC Wreck",
		"drivables\\marine-apc\\marine_apc_hulk.nif"),
)
GUN = (0x01000C71, 0x01000C68, "DrvCommonwealthTankCannon", "Commonwealth Tank Cannon")


def bounds(model):
	data = load(ROOT / "mod/meshes" / model.replace("\\", "/"))
	_, _, minimum, maximum, _, _ = scene_metrics(data.roots[0])
	return tuple(math.floor(v) for v in minimum) + tuple(math.ceil(v) for v in maximum)


def container(donor, spec):
	form, _, edid, name, model = spec
	record = deepcopy(donor)
	record.update(form_id=f"{form:08X}", editor_id=edid)
	record["subrecords"] = [
		{"type": "EDID", "text": edid + "\0"},
		{"type": "OBND", "hex": struct.pack("<6h", *bounds(model)).hex()},
		{"type": "FULL", "text": name + "\0"},
		{"type": "MODL", "text": model + "\0"},
		next(deepcopy(s) for s in donor["subrecords"] if s["type"] == "DATA"),
	]
	return record


def cannon(donor):
	form, _, edid, name = GUN
	record = deepcopy(donor)
	record.update(form_id=f"{form:08X}", editor_id=edid)
	for sub in record["subrecords"]:
		if sub["type"] == "EDID":
			sub["text"] = edid + "\0"
		elif sub["type"] == "FULL":
			sub["text"] = name + "\0"
	return record


def author(manifest):
	records = {int(r["form_id"], 16): r for r in manifest_records(manifest)}
	wanted = {spec[0]: spec[2] for spec in (*VEHICLES, GUN)}
	for form, edid in wanted.items():
		if form in records and records[form].get("editor_id") != edid:
			raise ValueError(f"{form:08X} belongs to {records[form].get('editor_id')}")
	containers = next(g["records"] for g in manifest["groups"] if g["signature"] == "CONT")
	weapons = next(g["records"] for g in manifest["groups"] if g["signature"] == "WEAP")
	containers[:] = [r for r in containers if int(r["form_id"], 16) not in wanted]
	containers.extend(container(records[spec[1]], spec) for spec in VEHICLES)
	weapons[:] = [r for r in weapons if int(r["form_id"], 16) != GUN[0]]
	weapons.append(cannon(records[GUN[1]]))
	containers.sort(key=lambda r: int(r["form_id"], 16))
	weapons.sort(key=lambda r: int(r["form_id"], 16))
	update_metadata(manifest)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	original = MANIFEST.read_bytes()
	manifest = json.loads(original)
	author(manifest)
	encoded = (json.dumps(manifest, indent="\t") + "\n").encode()
	data = build_esp(manifest)
	if args.check:
		if encoded != original or data != DEFAULT_DIST.read_bytes():
			raise SystemExit("FO4 vehicle records or ESP need rebuilding")
		print("FO4 vehicle records and ESP match the authored models")
	else:
		write_atomic(MANIFEST, encoded)
		write_atomic(DEFAULT_DIST, data)
		print("authored Commonwealth Tank, LVTP-8A, their wrecks and tank cannon")


if __name__ == "__main__":
	main()
