#!/usr/bin/env python3

import argparse
import struct
from pathlib import Path

from add_hopper_records import (build_record, find_record, header_fields,
	record_count, replace_values, rewrite_record, subrecords)


BPTD_ID = 0x01000B2C
CREA_ID = 0x01000B2D
DONOR_BPTD_ID = 0x01000B25
DONOR_CREA_ID = 0x01000B26
BOUNDS = (-49, -101, 0, 49, 101, 102)
SKELETON = b"drivables\\hoverbike\\skeleton.nif\0"
BODY = b"hoverbike.nif\0"


def rewrite(data):
	count_offset, _ = header_fields(data)
	header_count = struct.unpack_from("<I", data, count_offset)[0]
	actual_count = record_count(data)
	if header_count != actual_count:
		raise ValueError(f"TES4 record count is {header_count}, parsed {actual_count}")
	bptd = replace_values(subrecords(find_record(data, b"BPTD", DONOR_BPTD_ID)), {
		b"EDID": b"DrvHoverBikeBodyPartData\0",
		b"MODL": SKELETON,
		b"BPTN": b"Hover Bike\0",
	})
	crea = replace_values(subrecords(find_record(data, b"CREA", DONOR_CREA_ID)), {
		b"EDID": b"DrvHoverBike\0",
		b"FULL": b"Hover Bike\0",
		b"OBND": struct.pack("<6h", *BOUNDS),
		b"MODL": SKELETON,
		b"NIFZ": BODY,
		b"PNAM": struct.pack("<I", BPTD_ID),
	})
	for name in {b"SPLO", b"DEST", b"DSTD", b"DSTF", b"SCRI", b"PKID",
			b"ZNAM", b"LNAM", b"CNAM"}:
		if any(subrecord_name == name for subrecord_name, _ in crea):
			raise ValueError(f"unsafe donor subrecord {name.decode()} survived")
	data, added_bptd = rewrite_record(data, b"BPTD", BPTD_ID,
		build_record(b"BPTD", BPTD_ID, bptd))
	data, added_crea = rewrite_record(data, b"CREA", CREA_ID,
		build_record(b"CREA", CREA_ID, crea))
	count_offset, next_id_offset = header_fields(data)
	new_count = record_count(data)
	expected_count = actual_count + int(added_bptd) + int(added_crea)
	if new_count != expected_count:
		raise ValueError(f"record rewrite produced {new_count}, expected {expected_count}")
	data = bytearray(data)
	struct.pack_into("<I", data, count_offset, new_count)
	next_id = struct.unpack_from("<I", data, next_id_offset)[0]
	struct.pack_into("<I", data, next_id_offset, max(next_id, 0x0B2E))
	result = bytes(data)
	find_record(result, b"BPTD", BPTD_ID)
	find_record(result, b"CREA", CREA_ID)
	return result


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	args = parser.parse_args()
	path = Path(args.esp)
	output = rewrite(path.read_bytes())
	temporary = path.with_suffix(path.suffix + ".tmp")
	temporary.write_bytes(output)
	temporary.replace(path)
	print(f"{path}: BPTD {BPTD_ID:08X}, CREA {CREA_ID:08X}")


if __name__ == "__main__":
	main()
