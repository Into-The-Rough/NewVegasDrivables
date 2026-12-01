#!/usr/bin/env python3
#adds the vertibird flare explosion to esp_manifest.json: the vanilla stun grenade flash
#(FXFlashBangExplosion.NIF, Explosion768 light, concussion report) with no force and no
#damage, so a flare is a bright burst beside the hull and nothing else. safe to rerun

import hashlib
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
sys.path.insert(0, str(ROOT / "tools"))
from make_esp import build_esp

FORM_ID = 0x01000C6E
EXPLOSION768 = 0x00014BFF
CONCUSSION = 0x0004F35A


def hexsub(kind, data):
	return {"type": kind, "hex": data.hex()}


def textsub(kind, text):
	return {"type": kind, "text": text + "\0"}


def group(manifest, signature):
	for item in manifest["groups"]:
		if item["signature"] == signature:
			return item
	raise SystemExit(f"no {signature} group")


def editor_ids(manifest):
	return {item["editor_id"]: int(item["form_id"], 16) for grp in manifest["groups"] for item in grp["records"] if item.get("editor_id")}


#records nest under cell and world records, the count and the next id walk the whole tree
def walk(group):
	for record in group["records"]:
		yield record
		for child in record.get("children", []):
			yield from walk(child)
	for child in group.get("groups", []):
		yield from walk(child)


def finalise(manifest):
	records = [r for grp in manifest["groups"] for r in walk(grp)]
	manifest["record_count"] = len(records)
	highest = max(int(r["form_id"], 16) & 0xFFFFFF for r in records if int(r["form_id"], 16) >> 24 == 1)
	for item in manifest["header"]["subrecords"]:
		if item["type"] == "HEDR":
			old = bytes.fromhex(item["hex"])
			item["hex"] = (old[:4] + struct.pack("<II", manifest["record_count"], highest + 1)).hex()
	unhashed = dict(manifest)
	del unhashed["expected_sha256"]
	manifest["expected_sha256"] = hashlib.sha256(build_esp(unhashed)).hexdigest()
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	print(f"record_count {manifest['record_count']}, sha256 {manifest['expected_sha256']}")


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	edids = editor_ids(manifest)
	if "DrvFlare" in edids:
		print("DrvFlare already present")
		return
	if FORM_ID in edids.values():
		raise SystemExit(f"form {FORM_ID:08X} already used")
	#force, damage, radius, light, sound1, flags, ism, sound2, radiation radius/damage/distance, impact set, placed object
	data = struct.pack("<fffIIIIIfffII", 0.0, 0.0, 48.0, EXPLOSION768, CONCUSSION, 0x43, 0, 0, 0.0, 0.0, 0.0, 0, 0)
	group(manifest, "EXPL")["records"].append({
		"signature": "EXPL",
		"form_id": f"{FORM_ID:08X}",
		"flags": "00000000",
		"revision": "00000000",
		"version": 15,
		"unknown": 0,
		"subrecords": [
			textsub("EDID", "DrvFlare"),
			hexsub("OBND", bytes(12)),
			textsub("FULL", "Flare"),
			textsub("MODL", "Effects\\FXFlashBangExplosion.NIF"),
			hexsub("DATA", data),
		],
		"editor_id": "DrvFlare",
	})
	finalise(manifest)
	print(f"{FORM_ID:08X} DrvFlare")


if __name__ == "__main__":
	main()
