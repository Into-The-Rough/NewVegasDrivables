#!/usr/bin/env python3

import argparse
import struct
from pathlib import Path


RECORDS = {
	(b"CREA", 0x01000AE9): {
		b"EDID": b"DrvMotorcycle\0",
		b"MODL": b"drivables\\motorcycle\\skeleton.nif\0",
		b"NIFZ": b"motorcycle.nif\0",
	},
	(b"CONT", 0x01000AEA): {
		b"EDID": b"DrvMotorcycleHulk\0",
		b"MODL": b"drivables\\motorcycle\\motorcycle_hulk.nif\0",
	},
}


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


def pack_subrecord(name, value):
	return name + struct.pack("<H", len(value)) + value


def rewrite_record(record, replacements):
	body_size = struct.unpack_from("<I", record, 4)[0]
	subrecords = parse_subrecords(record[24:24 + body_size])
	editor_id = replacements[b"EDID"]
	if [value for name, value in subrecords if name == b"EDID"] != [editor_id]:
		raise ValueError(f"record is not {editor_id[:-1].decode()}")
	for name in replacements:
		if sum(subrecord_name == name for subrecord_name, _ in subrecords) != 1:
			raise ValueError(f"expected one {name.decode()} subrecord")
	updated = [(name, replacements.get(name, value)) for name, value in subrecords]
	new_body = b"".join(pack_subrecord(name, value) for name, value in updated)
	return record[:4] + struct.pack("<I", len(new_body)) + record[8:24] + new_body


def repath_motorcycle(path):
	data = path.read_bytes()
	if data[:4] != b"TES4":
		raise ValueError(f"{path}: missing TES4 header")
	tes4_end = 24 + struct.unpack_from("<I", data, 4)[0]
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
		if not any(key[0] == signature for key in RECORDS):
			groups.append(group)
			offset += group_size
			continue

		records = []
		record_offset = 24
		while record_offset < len(group):
			record_size = 24 + struct.unpack_from("<I", group, record_offset + 4)[0]
			record = group[record_offset:record_offset + record_size]
			key = (record[:4], struct.unpack_from("<I", record, 12)[0])
			if key in RECORDS:
				record = rewrite_record(record, RECORDS[key])
				found.add(key)
			records.append(record)
			record_offset += record_size
		if record_offset != len(group):
			raise ValueError(f"{path}: malformed {signature.decode()} group")
		body = b"".join(records)
		groups.append(group[:4] + struct.pack("<I", 24 + len(body)) + group[8:24] + body)
		offset += group_size

	if found != set(RECORDS):
		raise ValueError(f"{path}: missing records {set(RECORDS) - found}")
	output = data[:tes4_end] + b"".join(groups)
	temporary = path.with_suffix(path.suffix + ".tmp")
	temporary.write_bytes(output)
	temporary.replace(path)
	print(f"updated Motorcycle paths in {path}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="+", type=Path)
	args = parser.parse_args()
	for path in args.esp:
		repath_motorcycle(path)


if __name__ == "__main__":
	main()
