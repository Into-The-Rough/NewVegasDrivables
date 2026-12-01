#!/usr/bin/env python3

import argparse
import struct
from pathlib import Path


TARGETS = {
	(b"PROJ", 0x01000AE3): b"DrvHMGTracer\0",
	(b"WEAP", 0x01000AE4): b"DrvHMG\0",
}


def record_editor_id(record):
	body_size = struct.unpack_from("<I", record, 4)[0]
	body = record[24:24 + body_size]
	offset = 0
	while offset < len(body):
		name = body[offset:offset + 4]
		size = struct.unpack_from("<H", body, offset + 4)[0]
		value = body[offset + 6:offset + 6 + size]
		if name == b"EDID":
			return value
		offset += 6 + size
	return None


def decrement_record_count(tes4, amount):
	offset = 24
	while offset < len(tes4):
		name = tes4[offset:offset + 4]
		size = struct.unpack_from("<H", tes4, offset + 4)[0]
		if name == b"HEDR":
			if size != 12:
				raise ValueError("TES4 HEDR has the wrong size")
			count = struct.unpack_from("<I", tes4, offset + 10)[0]
			if count < amount:
				raise ValueError("TES4 HEDR record count is too small")
			struct.pack_into("<I", tes4, offset + 10, count - amount)
			return
		offset += 6 + size
	raise ValueError("TES4 HEDR is missing")


def remove_hotrod_hmg(path):
	data = path.read_bytes()
	if data[:4] != b"TES4":
		raise ValueError(f"{path}: missing TES4 header")
	tes4_size = struct.unpack_from("<I", data, 4)[0]
	tes4_end = 24 + tes4_size
	tes4 = bytearray(data[:tes4_end])
	groups = []
	found = set()
	offset = tes4_end
	while offset < len(data):
		if data[offset:offset + 4] != b"GRUP":
			raise ValueError(f"{path}: expected top-level GRUP at 0x{offset:X}")
		group_size = struct.unpack_from("<I", data, offset + 4)[0]
		if group_size < 24 or offset + group_size > len(data):
			raise ValueError(f"{path}: invalid GRUP size at 0x{offset:X}")
		group = data[offset:offset + group_size]
		signature = group[8:12]
		if not any(target[0] == signature for target in TARGETS):
			groups.append(group)
			offset += group_size
			continue

		kept = []
		record_offset = 24
		while record_offset < len(group):
			record_size = 24 + struct.unpack_from("<I", group, record_offset + 4)[0]
			record = group[record_offset:record_offset + record_size]
			key = (record[:4], struct.unpack_from("<I", record, 12)[0])
			if key in TARGETS:
				if record_editor_id(record) != TARGETS[key]:
					raise ValueError(f"{path}: form {key[1]:08X} has the wrong editor ID")
				found.add(key)
			else:
				kept.append(record)
			record_offset += record_size
		if record_offset != len(group):
			raise ValueError(f"{path}: malformed {signature.decode()} group")
		if kept:
			body = b"".join(kept)
			groups.append(group[:4] + struct.pack("<I", 24 + len(body)) + group[8:24] + body)
		offset += group_size

	if found != set(TARGETS):
		raise ValueError(f"{path}: missing records {set(TARGETS) - found}")
	decrement_record_count(tes4, len(found))
	output = bytes(tes4) + b"".join(groups)
	for signature, form_id in TARGETS:
		if struct.pack("<I", form_id) in output:
			raise ValueError(f"{path}: retained reference to {form_id:08X}")
	temporary = path.with_suffix(path.suffix + ".tmp")
	temporary.write_bytes(output)
	temporary.replace(path)
	print(f"removed Hotrod HMG records from {path}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="+", type=Path)
	args = parser.parse_args()
	for path in args.esp:
		remove_hotrod_hmg(path)


if __name__ == "__main__":
	main()
