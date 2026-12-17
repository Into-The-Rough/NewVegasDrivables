#!/usr/bin/env python3

import argparse
import json
from pathlib import Path

from make_esp import DEFAULT_MANIFEST, update_metadata


FORM_ID = "01000B97"
EDITOR_ID = "DrvHorseFeed"


def horse_feed_record():
	return {
		"signature": "MISC",
		"form_id": FORM_ID,
		"flags": "00000000",
		"revision": "00000000",
		"version": 15,
		"unknown": 0,
		"subrecords": [
			{"type": "EDID", "text": f"{EDITOR_ID}\u0000"},
			{"type": "OBND", "hex": "fcfff8fffdff030008000400"},
			{"type": "FULL", "text": "Livestock Feed\u0000"},
			{"type": "MODL", "text": "landscape\\plants\\Maize_HealthyPDrop.NIF\u0000"},
			{"type": "ICON", "text": "interface\\icons\\pipboyimages\\items\\items_fresh_maize.dds\u0000"},
			{"type": "DATA", "hex": "050000000000003f"},
		],
		"editor_id": EDITOR_ID,
	}


def add_record(manifest):
	record = horse_feed_record()
	for group in manifest["groups"]:
		for existing in group["records"]:
			if existing["form_id"] == FORM_ID and existing.get("editor_id") != EDITOR_ID:
				raise ValueError(f"FormID {FORM_ID} is already used by {existing.get('editor_id')}")
			if existing.get("editor_id") == EDITOR_ID:
				if existing != record:
					raise ValueError(f"{EDITOR_ID} differs from the authored record")
				return False
	for group in manifest["groups"]:
		if group["signature"] == "MISC":
			group["records"].append(record)
			return True
	raise ValueError("manifest has no MISC group")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
	args = parser.parse_args()
	manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
	added = add_record(manifest)
	update_metadata(manifest)
	args.manifest.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	print(f"{'added' if added else 'verified'} {EDITOR_ID} {FORM_ID}")


if __name__ == "__main__":
	main()
