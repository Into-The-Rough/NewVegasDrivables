import argparse
import struct
from pathlib import Path


SIGNATURE = b"KEYM"
FORM_ID = 0x01000AE1
EDITOR_ID = b"DrvVehicleKey\0"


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


def decrement_record_count(tes4):
	offset = 24
	while offset < len(tes4):
		name = tes4[offset:offset + 4]
		size = struct.unpack_from("<H", tes4, offset + 4)[0]
		if name == b"HEDR":
			if size != 12:
				raise ValueError("TES4 HEDR has the wrong size")
			count = struct.unpack_from("<I", tes4, offset + 10)[0]
			if count == 0:
				raise ValueError("TES4 HEDR record count is already zero")
			struct.pack_into("<I", tes4, offset + 10, count - 1)
			return
		offset += 6 + size
	raise ValueError("TES4 HEDR is missing")


def remove_vehicle_key(path):
	data = path.read_bytes()
	if data[:4] != b"TES4":
		raise ValueError(f"{path}: missing TES4 header")
	tes4_size = struct.unpack_from("<I", data, 4)[0]
	tes4_end = 24 + tes4_size
	tes4 = bytearray(data[:tes4_end])
	groups = []
	found = 0
	offset = tes4_end
	while offset < len(data):
		if data[offset:offset + 4] != b"GRUP":
			raise ValueError(f"{path}: expected top-level GRUP at 0x{offset:X}")
		group_size = struct.unpack_from("<I", data, offset + 4)[0]
		if group_size < 24 or offset + group_size > len(data):
			raise ValueError(f"{path}: invalid GRUP size at 0x{offset:X}")
		group = data[offset:offset + group_size]
		if group[8:12] != SIGNATURE:
			groups.append(group)
			offset += group_size
			continue

		kept = []
		record_offset = 24
		while record_offset < len(group):
			if group[record_offset:record_offset + 4] == b"GRUP":
				raise ValueError(f"{path}: nested KEYM groups are unsupported")
			record_size = 24 + struct.unpack_from("<I", group, record_offset + 4)[0]
			record = group[record_offset:record_offset + record_size]
			form_id = struct.unpack_from("<I", record, 12)[0]
			if record[:4] == SIGNATURE and form_id == FORM_ID:
				if record_editor_id(record) != EDITOR_ID:
					raise ValueError(f"{path}: form {FORM_ID:08X} is not {EDITOR_ID[:-1].decode()}")
				found += 1
			else:
				kept.append(record)
			record_offset += record_size
		if record_offset != len(group):
			raise ValueError(f"{path}: malformed KEYM group")
		if kept:
			body = b"".join(kept)
			groups.append(group[:4] + struct.pack("<I", 24 + len(body)) + group[8:24] + body)
		offset += group_size

	if found != 1:
		raise ValueError(f"{path}: expected one vehicle key record, found {found}")
	decrement_record_count(tes4)
	output = bytes(tes4) + b"".join(groups)
	temporary = path.with_suffix(path.suffix + ".tmp")
	temporary.write_bytes(output)
	temporary.replace(path)
	print(f"removed DrvVehicleKey from {path}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="+", type=Path)
	args = parser.parse_args()
	for path in args.esp:
		remove_vehicle_key(path)


if __name__ == "__main__":
	main()
