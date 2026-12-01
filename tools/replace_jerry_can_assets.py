import argparse
import struct
from pathlib import Path


FORM_ID = 0x01000AE2
EDITOR_ID = b"DrvJerrycan\0"
REPLACEMENTS = {
	b"OBND": struct.pack("<6h", -13, -6, 0, 13, 6, 34),
	b"MODL": b"drivables\\clutter\\jerry_can.nif\0",
	b"ICON": b"drivables\\interface\\icons\\jerry_can.dds\0",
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
	if len(value) > 0xFFFF:
		raise ValueError(f"{name.decode()} is too large")
	return name + struct.pack("<H", len(value)) + value


def rewrite_record(record):
	body_size = struct.unpack_from("<I", record, 4)[0]
	body = record[24:24 + body_size]
	subrecords = parse_subrecords(body)
	if [value for name, value in subrecords if name == b"EDID"] != [EDITOR_ID]:
		raise ValueError(f"form {FORM_ID:08X} is not {EDITOR_ID[:-1].decode()}")
	for name in REPLACEMENTS:
		if sum(subrecord_name == name for subrecord_name, _ in subrecords) != 1:
			raise ValueError(f"expected one {name.decode()} subrecord")
	updated = [(name, REPLACEMENTS.get(name, value)) for name, value in subrecords]
	new_body = b"".join(pack_subrecord(name, value) for name, value in updated)
	return record[:4] + struct.pack("<I", len(new_body)) + record[8:24] + new_body


def replace_jerry_can(path):
	data = path.read_bytes()
	if data[:4] != b"TES4":
		raise ValueError(f"{path}: missing TES4 header")
	tes4_end = 24 + struct.unpack_from("<I", data, 4)[0]
	offset = tes4_end
	groups = []
	found = 0
	while offset < len(data):
		if data[offset:offset + 4] != b"GRUP":
			raise ValueError(f"{path}: expected top-level GRUP at 0x{offset:X}")
		group_size = struct.unpack_from("<I", data, offset + 4)[0]
		if group_size < 24 or offset + group_size > len(data):
			raise ValueError(f"{path}: invalid GRUP size at 0x{offset:X}")
		group = data[offset:offset + group_size]
		if group[8:12] != b"MISC":
			groups.append(group)
			offset += group_size
			continue

		records = []
		record_offset = 24
		while record_offset < len(group):
			if group[record_offset:record_offset + 4] == b"GRUP":
				raise ValueError(f"{path}: nested MISC groups are unsupported")
			record_size = 24 + struct.unpack_from("<I", group, record_offset + 4)[0]
			record = group[record_offset:record_offset + record_size]
			form_id = struct.unpack_from("<I", record, 12)[0]
			if record[:4] == b"MISC" and form_id == FORM_ID:
				record = rewrite_record(record)
				found += 1
			records.append(record)
			record_offset += record_size
		if record_offset != len(group):
			raise ValueError(f"{path}: malformed MISC group")
		body = b"".join(records)
		groups.append(group[:4] + struct.pack("<I", 24 + len(body)) + group[8:24] + body)
		offset += group_size

	if found != 1:
		raise ValueError(f"{path}: expected one DrvJerrycan record, found {found}")
	output = data[:tes4_end] + b"".join(groups)
	temporary = path.with_suffix(path.suffix + ".tmp")
	temporary.write_bytes(output)
	temporary.replace(path)
	print(f"updated DrvJerrycan assets in {path}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="+", type=Path)
	args = parser.parse_args()
	for path in args.esp:
		replace_jerry_can(path)


if __name__ == "__main__":
	main()
