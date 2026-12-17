#!/usr/bin/env python3
"""Author DrvBighorner and DrvBrahmin CREA records and Mojave ACRE placements in New Vegas Drivables.esm."""
import argparse
import json
import math
import struct
from pathlib import Path

from add_encounter_records import esm_records, group, record
from make_esp import (
	DEFAULT_DIST,
	build_esp,
	build_record,
	manifest_records,
	update_metadata,
	write_atomic,
)

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
WASTELAND_PERSISTENT = 0x846EA

BIGHORNER_ID = 0x01000E84
BRAHMIN_ID = 0x01000E85

DONOR_BIGHORNER = 0x00108020  # NVCrBigHorner (CSCR 0x00137A11 AudioTemplateBigHorner)
DONOR_BRAHMIN = 0x0001CFA2    # CrBrahmin (CSCR 0x00028047 AudioTemplateBrahmin)

# Friendly mount factions & sandbox package copied from DrvHorseCreature
MOUNT_ACBS = bytes.fromhex("400000446400000001000000000064000000000023000000")
MOUNT_SNAMS = (bytes.fromhex("ff36170000000000"), bytes.fromhex("f40c000100000000"))
MOUNT_AIDT = bytes.fromhex("0000323200000000000000000000000000000000")
MOUNT_PKID = struct.pack("<I", 0x01000C38)

CREATURES = (
	{
		"fid": BIGHORNER_ID,
		"edid": "DrvBighorner",
		"full": "Saddled Bighorner",
		"donor": DONOR_BIGHORNER,
		"modl": "Creatures\\DrvBighorner\\skeleton.nif",
		"nifz": ("nvbighorner.nif", "bighorner_saddle.nif"),
		"scale": 1.20,
		"health": 850,
		"obnd": (-44, -64, 0, 44, 112, 146),
	},
	{
		"fid": BRAHMIN_ID,
		"edid": "DrvBrahmin",
		"full": "Pack Brahmin Mount",
		"donor": DONOR_BRAHMIN,
		"modl": "Creatures\\DrvBrahmin\\skeleton.nif",
		"nifz": ("brahmin.nif", "brahmin_saddle.nif"),
		"scale": 1.25,
		"health": 950,
		"obnd": (-46, -80, 0, 46, 104, 128),
	},
)

# Ground-truthed Mojave placements (persistent enabled ACREs in WastelandNV 0x846EA)
OWNERS = {
	"DrvBrahminNovacREF": 0x000B8FA0,  # DustyMcBride
	"DrvBrahminTradingPost188REF": 0x000E5F36,  # 188Samuel
}

PLACEMENTS = (
	(0x01000E86, BIGHORNER_ID, "DrvBighornerGoodspringsREF", (-68510.0, 3920.0, 8360.0, 135.0)),
	(0x01000E87, BIGHORNER_ID, "DrvBighornerJacobstownREF", (-109020.0, 94070.0, 11916.0, 155.0)),
	(0x01000E88, BRAHMIN_ID, "DrvBrahminNovacREF", (20210.0, -33120.0, 6922.0, 210.0)),
	(0x01000E89, BRAHMIN_ID, "DrvBrahminTradingPost188REF", (31660.0, 32380.0, 5482.0, 315.0)),
)


def sub(kind, data: bytes):
	return {"type": kind, "hex": data.hex()}


def make_creature_record(spec, donor_subs):
	drop = {"EDID", "FULL", "OBND", "MODL", "MODT", "NIFZ", "NIFT", "ACBS", "SNAM", "AIDT", "PKID", "TPLT", "SCRI", "INAM", "CNTO", "SPLO", "BNAM", "DATA"}
	kept = []
	data_raw = None
	for kind, payload in donor_subs:
		if kind == "DATA":
			data_raw = bytearray(payload)
		if kind in drop:
			continue
		if kind in ("MODL", "FULL", "EDID"):
			kept.append({"type": kind, "text": payload.decode("latin1")})
		else:
			kept.append(sub(kind, payload))

	if data_raw is None or len(data_raw) < 17:
		data_raw = bytearray(bytes.fromhex("00283232bc020000000008030704030405"))
	struct.pack_into("<h", data_raw, 4, spec["health"])

	nifz_bytes = ("\0".join(spec["nifz"]) + "\0\0").encode("ascii")
	pre_nifz = [s for s in kept if s["type"] in ("EITM", "EAMT")]
	post_snam = [s for s in kept if s["type"] == "VTCK"]
	post_data_pre_bnam = [s for s in kept if s["type"] in ("RNAM", "ZNAM", "PNAM", "TNAM")]
	post_bnam = [s for s in kept if s["type"] not in ("EITM", "EAMT", "VTCK", "RNAM", "ZNAM", "PNAM", "TNAM")]
	subs = [
		{"type": "EDID", "text": spec["edid"] + "\0"},
		sub("OBND", struct.pack("<6h", *spec["obnd"])),
		{"type": "FULL", "text": spec["full"] + "\0"},
		{"type": "MODL", "text": spec["modl"] + "\0"},
		*pre_nifz,
		sub("NIFZ", nifz_bytes),
		sub("NIFT", bytes(4)),
		sub("ACBS", MOUNT_ACBS),
		*(sub("SNAM", s) for s in MOUNT_SNAMS),
		*post_snam,
		sub("AIDT", MOUNT_AIDT),
		sub("PKID", MOUNT_PKID),
		sub("DATA", bytes(data_raw)),
		*post_data_pre_bnam,
		sub("BNAM", struct.pack("<f", spec["scale"])),
		*post_bnam,
	]
	return record("CREA", spec["fid"], spec["edid"], subs)


def author(manifest):
	existing = {int(r["form_id"], 16): r for r in manifest_records(manifest)}
	donors = esm_records({("CREA", c["donor"]) for c in CREATURES})

	crea_group = group(manifest, "CREA")["records"]
	for spec in CREATURES:
		fid = spec["fid"]
		if fid in existing and existing[fid].get("editor_id") != spec["edid"]:
			raise ValueError(f"{fid:08X} belongs to {existing[fid].get('editor_id')}")
		rec = make_creature_record(spec, donors[("CREA", spec["donor"])])
		crea_group[:] = [r for r in crea_group if int(r["form_id"], 16) != fid]
		crea_group.append(rec)
		existing[fid] = rec
	crea_group.sort(key=lambda r: int(r["form_id"], 16))

	persistent = existing[WASTELAND_PERSISTENT]["children"][0]["groups"][0]["records"]
	for fid, base_id, edid, (x, y, z, yaw_deg) in PLACEMENTS:
		if fid in existing and existing[fid].get("editor_id") != edid:
			raise ValueError(f"{fid:08X} belongs to {existing[fid].get('editor_id')}")
		acre = {
			"signature": "ACRE",
			"form_id": f"{fid:08X}",
			"editor_id": edid,
			"flags": "00000400",
			"revision": "00000000",
			"version": 15,
			"unknown": 0,
			"subrecords": [
				{"type": "EDID", "text": edid + "\0"},
				sub("NAME", struct.pack("<I", base_id)),
				sub("DATA", struct.pack("<6f", x, y, z, 0.0, 0.0, math.radians(yaw_deg))),
			],
		}
		if edid in OWNERS:
			acre["subrecords"].insert(-1, sub("XOWN", struct.pack("<I", OWNERS[edid])))
		if fid in existing:
			persistent[persistent.index(existing[fid])] = acre
		else:
			persistent.append(acre)
		existing[fid] = acre

	update_metadata(manifest)


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	original = MANIFEST.read_bytes()
	manifest = json.loads(original)
	before = {r["form_id"]: build_record(r) for r in manifest_records(manifest)}
	managed = {f"{c['fid']:08X}" for c in CREATURES} | {f"{p[0]:08X}" for p in PLACEMENTS}
	author(manifest)
	for r in manifest_records(manifest):
		if r["form_id"] not in managed and r["form_id"] in before:
			assert build_record(r) == before[r["form_id"]], r["form_id"]
	encoded = (json.dumps(manifest, indent="\t") + "\n").encode("utf-8")
	binary = build_esp(manifest)
	if args.check:
		if original != encoded or DEFAULT_DIST.read_bytes() != binary:
			raise SystemExit("creature mount records or dist ESM need rebuilding")
		print("creature mount records and dist ESM match")
		return
	write_atomic(MANIFEST, encoded)
	write_atomic(DEFAULT_DIST, binary)
	print(f"authored {len(CREATURES)} CREA mounts + {len(PLACEMENTS)} Mojave ACRE placements; {manifest['record_count']} records")


if __name__ == "__main__":
	main()
