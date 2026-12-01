#!/usr/bin/env python3
import argparse
import struct
from pathlib import Path


FORM_ID = 0x01000B1B
EDITOR_ID = b"DrvStuntRamp\0"
FULL_NAME = b"Wooden Stunt Ramp\0"
BOUNDS = (-347, -1432, 0, 347, 0, 306)
MODEL = b"drivables\\stunt_ramp.nif\0"


def pack_subrecord(name, value):
	return name + struct.pack("<H", len(value)) + value


def build_record():
	body = b"".join(pack_subrecord(name, value) for name, value in (
		(b"EDID", EDITOR_ID),
		(b"OBND", struct.pack("<6h", *BOUNDS)),
		(b"FULL", FULL_NAME),
		(b"MODL", MODEL),
	))
	return b"STAT" + struct.pack("<IIIIHH", len(body), 0, FORM_ID, 0, 0x0F, 0) + body


def header_fields(data):
	end = 24 + struct.unpack_from("<I", data, 4)[0]
	offset = 24
	while offset < end:
		name = data[offset:offset + 4]
		size = struct.unpack_from("<H", data, offset + 4)[0]
		if name == b"HEDR":
			if size != 12:
				raise ValueError("TES4 HEDR has the wrong size")
			value = offset + 6
			return value + 4, value + 8
		offset += 6 + size
	raise ValueError("TES4 HEDR is missing")


def top_groups(data):
	offset = 24 + struct.unpack_from("<I", data, 4)[0]
	while offset < len(data):
		if data[offset:offset + 4] != b"GRUP":
			raise ValueError(f"expected top-level GRUP at 0x{offset:X}")
		size = struct.unpack_from("<I", data, offset + 4)[0]
		if size < 24 or offset + size > len(data):
			raise ValueError(f"invalid GRUP size at 0x{offset:X}")
		yield offset, size, data[offset + 8:offset + 12]
		offset += size


def records(data, group_offset, group_size):
	offset = group_offset + 24
	end = group_offset + group_size
	while offset < end:
		if data[offset:offset + 4] == b"GRUP":
			raise ValueError("unexpected nested top-level group")
		size = struct.unpack_from("<I", data, offset + 4)[0]
		record_end = offset + 24 + size
		if record_end > end:
			raise ValueError(f"invalid record size at 0x{offset:X}")
		yield offset, record_end, data[offset:offset + 4], struct.unpack_from("<I", data, offset + 12)[0]
		offset = record_end


def rewrite(data):
	groups = list(top_groups(data))
	stat_group = next((group for group in groups if group[2] == b"STAT"), None)
	target = None
	for group_offset, group_size, _ in groups:
		for start, end, signature, form_id in records(data, group_offset, group_size):
			if form_id != FORM_ID:
				continue
			if signature != b"STAT":
				raise ValueError(f"form ID {FORM_ID:08X} is already a {signature.decode(errors='replace')}")
			target = (start, end)

	record = build_record()
	result = bytearray(data)
	inserted = target is None
	if target:
		start, end = target
		delta = len(record) - (end - start)
		result[start:end] = record
		assert stat_group is not None
		struct.pack_into("<I", result, stat_group[0] + 4, stat_group[1] + delta)
	elif stat_group:
		group_offset, group_size, _ = stat_group
		insert_at = group_offset + group_size
		for start, _, _, form_id in records(data, group_offset, group_size):
			if form_id > FORM_ID:
				insert_at = start
				break
		result[insert_at:insert_at] = record
		struct.pack_into("<I", result, group_offset + 4, group_size + len(record))
	else:
		group = b"GRUP" + struct.pack("<I", 24 + len(record)) + b"STAT" + struct.pack("<iHHI", 0, 0, 0, 0) + record
		result.extend(group)

	count_offset, next_id_offset = header_fields(result)
	if inserted:
		count = struct.unpack_from("<I", result, count_offset)[0]
		struct.pack_into("<I", result, count_offset, count + 1)
	next_id = struct.unpack_from("<I", result, next_id_offset)[0]
	struct.pack_into("<I", result, next_id_offset, max(next_id, 0x0B1C))
	return bytes(result)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	args = parser.parse_args()
	path = Path(args.esp)
	path.write_bytes(rewrite(path.read_bytes()))
	print(f"{path}: STAT {FORM_ID:08X} -> {EDITOR_ID[:-1].decode()}")


if __name__ == "__main__":
	main()
