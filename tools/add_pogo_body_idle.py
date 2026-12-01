#!/usr/bin/env python3
import argparse
import struct
from pathlib import Path

from add_hopper_records import (build_record, find_record, header_fields,
	record_count, rewrite_record)


FORM_ID = 0x01000B2B
EDITOR_ID = b"DrvPogoBodyIdle\0"
MODEL = b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvPogoRider.kf\0"


def idle_record():
	return build_record(b"IDLE", FORM_ID, (
		(b"EDID", EDITOR_ID),
		(b"MODL", MODEL),
		(b"ANAM", b"\0" * 8),
		(b"DATA", struct.pack("<BBBBHBB", 0x47, 0, 0, 0, 0, 1, 0)),
	))


def rewrite(data):
	count_offset, next_id_offset = header_fields(data)
	header_count = struct.unpack_from("<I", data, count_offset)[0]
	actual_count = record_count(data)
	if header_count != actual_count:
		raise ValueError(f"TES4 record count is {header_count}, parsed {actual_count}")
	data, inserted = rewrite_record(data, b"IDLE", FORM_ID, idle_record())
	new_count = record_count(data)
	if new_count != actual_count + int(inserted):
		raise ValueError("Pogo body idle rewrite changed the wrong record count")
	result = bytearray(data)
	count_offset, next_id_offset = header_fields(result)
	struct.pack_into("<I", result, count_offset, new_count)
	next_id = struct.unpack_from("<I", result, next_id_offset)[0]
	struct.pack_into("<I", result, next_id_offset, max(next_id, 0x0B2C))
	result = bytes(result)
	find_record(result, b"IDLE", FORM_ID)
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
	print(f"{path}: IDLE {FORM_ID:08X} -> {EDITOR_ID[:-1].decode()}")


if __name__ == "__main__":
	main()
