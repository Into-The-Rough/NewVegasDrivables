#!/usr/bin/env python3
"""Repurpose the unused B05 container as Corvega's parked collision proxy."""

import argparse
import struct
from pathlib import Path


FORM_ID = 0x01000B05
EDID = b"DrvCorvegaParkedProxy\0"
OBND = struct.pack("<6h", -97, -238, 0, 97, 214, 102)
MODL = b"drivables\\corvega\\corvega_parkedproxy.nif\0"


def pack_subrecord(name, value):
	if len(value) > 0xFFFF:
		raise ValueError(f"{name.decode()} is too large")
	return name + struct.pack("<H", len(value)) + value


def parse_subrecords(body):
	result = []
	offset = 0
	while offset < len(body):
		if offset + 6 > len(body):
			raise ValueError("truncated subrecord header")
		name = body[offset:offset + 4]
		size = struct.unpack_from("<H", body, offset + 4)[0]
		end = offset + 6 + size
		if end > len(body):
			raise ValueError(f"truncated {name.decode(errors='replace')} subrecord")
		result.append((name, body[offset + 6:end]))
		offset = end
	return result


def find_cont_group(data):
	tes4_end = 24 + struct.unpack_from("<I", data, 4)[0]
	offset = tes4_end
	while offset < len(data):
		if data[offset:offset + 4] != b"GRUP":
			raise ValueError(f"expected top-level GRUP at 0x{offset:X}")
		size = struct.unpack_from("<I", data, offset + 4)[0]
		if size < 24 or offset + size > len(data):
			raise ValueError(f"invalid GRUP size at 0x{offset:X}")
		if data[offset + 8:offset + 12] == b"CONT":
			return offset, size
		offset += size
	raise ValueError("top-level CONT group is missing")


def find_record(data, group_offset, group_size):
	offset = group_offset + 24
	end = group_offset + group_size
	while offset < end:
		if data[offset:offset + 4] == b"GRUP":
			raise ValueError("unexpected nested group in top-level CONT group")
		size = struct.unpack_from("<I", data, offset + 4)[0]
		record_end = offset + 24 + size
		if record_end > end:
			raise ValueError(f"invalid record size at 0x{offset:X}")
		if data[offset:offset + 4] == b"CONT" and struct.unpack_from("<I", data, offset + 12)[0] == FORM_ID:
			return offset, record_end
		offset = record_end
	raise ValueError(f"CONT {FORM_ID:08X} is missing")


def rewrite(data):
	group_offset, group_size = find_cont_group(data)
	record_offset, record_end = find_record(data, group_offset, group_size)
	header = bytearray(data[record_offset:record_offset + 24])
	flags = struct.unpack_from("<I", header, 8)[0]
	if flags & 0x00040000:
		raise ValueError("compressed target records are unsupported")
	body = data[record_offset + 24:record_end]
	subrecords = parse_subrecords(body)
	if sum(name == b"EDID" for name, _ in subrecords) != 1:
		raise ValueError("target record must have one EDID")
	if sum(name == b"OBND" for name, _ in subrecords) != 1:
		raise ValueError("target record must have one OBND")

	updated = []
	for name, value in subrecords:
		if name == b"EDID":
			updated.append((name, EDID))
		elif name == b"OBND":
			updated.append((name, OBND))
		elif name != b"MODL":
			updated.append((name, value))
	insert_at = next((index for index, (name, _) in enumerate(updated) if name == b"DATA"), len(updated))
	updated.insert(insert_at, (b"MODL", MODL))
	new_body = b"".join(pack_subrecord(name, value) for name, value in updated)
	struct.pack_into("<I", header, 4, len(new_body))
	new_record = bytes(header) + new_body
	delta = len(new_record) - (record_end - record_offset)
	result = bytearray(data[:record_offset] + new_record + data[record_end:])
	struct.pack_into("<I", result, group_offset + 4, group_size + delta)
	return bytes(result)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	args = parser.parse_args()
	path = Path(args.esp)
	original = path.read_bytes()
	updated = rewrite(original)
	path.write_bytes(updated)
	print(f"{path}: CONT {FORM_ID:08X} -> {EDID[:-1].decode()}")


if __name__ == "__main__":
	main()
