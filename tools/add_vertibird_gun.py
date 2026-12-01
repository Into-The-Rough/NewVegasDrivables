#!/usr/bin/env python3
"""clone the vanilla minigun into the esp as the vertibird nose gun.

sibling-form rule: the mounted-weapon fire path resolves sWeaponID against the
vehicle's own mod index, so the WEAP must live in New Vegas Drivables.esm. vanilla
subrecord references (sounds, projectile, ammo) stay valid master references.
"""
import argparse
import struct
import zlib
from pathlib import Path

from add_hopper_records import (build_record, find_record, header_fields,
	record_count, rewrite_record, subrecords)

ESM = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm")
DONOR_WEAP = 0x00089C51		#VertibirdGun, the canonical VB-02 energy cannon
GUN_ID = 0x01000B4A


def donor_record():
	data = ESM.read_bytes()
	record = find_record(data, b"WEAP", DONOR_WEAP)
	flags = struct.unpack_from("<I", record, 8)[0]
	body = record[24:]
	if flags & 0x00040000:
		size = struct.unpack_from("<I", body, 0)[0]
		body = zlib.decompress(body[4:])
		if len(body) != size:
			raise ValueError("decompressed size mismatch")
	return list(subrecords(b"WEAP" + struct.pack("<IIIIHH",
		len(body), 0, DONOR_WEAP, 0, 0x0F, 0) + body))


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	args = parser.parse_args()
	values = []
	for name, value in donor_record():
		if name == b"EDID":
			value = b"DrvVertibirdGun\0"
		elif name == b"FULL":
			value = b"Vertibird Nose Gun\0"
		elif name == b"NNAM":
			value = b"ProjectileNode\0"	#the donor airframe's muzzle node name
		elif name in (b"SCRI", b"REPL", b"BIPL"):
			continue	#no donor script or lists ride along
		values.append((name, value))
	path = Path(args.esp)
	data = path.read_bytes()
	count_offset, next_id_offset = header_fields(data)
	before = record_count(data)
	data, added = rewrite_record(data, b"WEAP", GUN_ID,
		build_record(b"WEAP", GUN_ID, values))
	result = bytearray(data)
	struct.pack_into("<I", result, count_offset, before + int(added))
	next_id = struct.unpack_from("<I", result, next_id_offset)[0]
	struct.pack_into("<I", result, next_id_offset, max(next_id, 0x0B4B))
	find_record(bytes(result), b"WEAP", GUN_ID)
	temporary = path.with_suffix(path.suffix + ".tmp")
	temporary.write_bytes(bytes(result))
	temporary.replace(path)
	print(f"{path}: WEAP {GUN_ID:08X} ({len(values)} subrecords)")


if __name__ == "__main__":
	main()
