#!/usr/bin/env python3
"""Add or update the flatbed's dedicated parked collision proxy record."""

import argparse
import struct
from pathlib import Path

from add_corvega_parked_proxy import find_cont_group, pack_subrecord


FORM_ID = 0x01000B08
EDID = b"DrvTruckFlatbedParkedProxy\0"
OBND = struct.pack("<6h", -123, -391, 0, 123, 301, 243)
MODL = b"drivables\\truck_flatbed\\truck_flatbed_parkedproxy.nif\0"


def build_record(form_id=FORM_ID, edid=EDID, obnd=OBND, modl=MODL):
	body = b"".join(pack_subrecord(name, value) for name, value in (
		(b"EDID", edid), (b"OBND", obnd), (b"MODL", modl),
		(b"DATA", struct.pack("<Bf", 0, 0.0))))
	return b"CONT" + struct.pack("<IIIIHH", len(body), 0, form_id, 0, 0x0F, 0) + body


def header_record_count(data):
	tes4_size = struct.unpack_from("<I", data, 4)[0]
	offset = 24
	end = 24 + tes4_size
	while offset < end:
		name = data[offset:offset + 4]
		size = struct.unpack_from("<H", data, offset + 4)[0]
		if name == b"HEDR":
			if size != 12:
				raise ValueError("TES4 HEDR has the wrong size")
			return offset + 6 + 4
		offset += 6 + size
	raise ValueError("TES4 HEDR is missing")


def rewrite(data, form_id=FORM_ID, edid=EDID, obnd=OBND, modl=MODL):
	target_id = form_id
	group_offset, group_size = find_cont_group(data)
	group_end = group_offset + group_size
	offset = group_offset + 24
	target = None
	insert_at = group_end
	while offset < group_end:
		if data[offset:offset + 4] == b"GRUP":
			raise ValueError("unexpected nested group in top-level CONT group")
		size = struct.unpack_from("<I", data, offset + 4)[0]
		record_end = offset + 24 + size
		if record_end > group_end:
			raise ValueError(f"invalid record size at 0x{offset:X}")
		current_id = struct.unpack_from("<I", data, offset + 12)[0]
		if current_id == target_id:
			target = (offset, record_end)
			break
		if current_id > target_id and insert_at == group_end:
			insert_at = offset
		offset = record_end

	record = build_record(target_id, edid, obnd, modl)
	result = bytearray(data)
	if target:
		start, end = target
		delta = len(record) - (end - start)
		result[start:end] = record
	else:
		delta = len(record)
		result[insert_at:insert_at] = record
		count_offset = header_record_count(result)
		count = struct.unpack_from("<I", result, count_offset)[0]
		struct.pack_into("<I", result, count_offset, count + 1)
	struct.pack_into("<I", result, group_offset + 4, group_size + delta)
	return bytes(result)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	args = parser.parse_args()
	path = Path(args.esp)
	updated = rewrite(path.read_bytes())
	path.write_bytes(updated)
	print(f"{path}: CONT {FORM_ID:08X} -> {EDID[:-1].decode()}")


if __name__ == "__main__":
	main()
