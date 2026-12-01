#!/usr/bin/env python3

import argparse
import struct
from pathlib import Path


BPTD_ID = 0x01000B25
CREA_ID = 0x01000B26
DONOR_BPTD_ID = 0x01000B00
DONOR_CREA_ID = 0x01000B01
BOUNDS = (-28, -28, 0, 28, 28, 73)
SKELETON = b"drivables\\hopper\\skeleton.nif\0"
BODY = b"hopper.nif\0"


def subrecords(record):
	size = struct.unpack_from("<I", record, 4)[0]
	body = record[24:24 + size]
	result = []
	offset = 0
	while offset < len(body):
		name = body[offset:offset + 4]
		length = struct.unpack_from("<H", body, offset + 4)[0]
		result.append((name, body[offset + 6:offset + 6 + length]))
		offset += 6 + length
	if offset != len(body):
		raise ValueError("record has malformed subrecords")
	return result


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
			size = struct.unpack_from("<I", data, offset + 4)[0]
			if size < 24 or offset + size > end:
				raise ValueError(f"invalid child group at 0x{offset:X}")
			yield from records(data, offset, size)
			offset += size
			continue
		size = struct.unpack_from("<I", data, offset + 4)[0]
		record_end = offset + 24 + size
		if record_end > end:
			raise ValueError(f"invalid record size at 0x{offset:X}")
		yield offset, record_end, data[offset:offset + 4], \
			struct.unpack_from("<I", data, offset + 12)[0]
		offset = record_end


def find_record(data, signature, form_id):
	for group_offset, group_size, _ in top_groups(data):
		for start, end, record_signature, record_form_id in records(
				data, group_offset, group_size):
			if record_form_id == form_id:
				if record_signature != signature:
					raise ValueError(
						f"form {form_id:08X} is {record_signature.decode(errors='replace')}, "
						f"not {signature.decode()}")
				return data[start:end]
	raise ValueError(f"{signature.decode()} {form_id:08X} is missing")


def build_record(signature, form_id, values):
	body = b"".join(name + struct.pack("<H", len(value)) + value
		for name, value in values)
	return signature + struct.pack("<IIIIHH", len(body), 0, form_id, 0, 0x0F, 0) + body


def rewrite_record(data, signature, form_id, value):
	groups = list(top_groups(data))
	group = next((entry for entry in groups if entry[2] == signature), None)
	target = None
	for group_offset, group_size, _ in groups:
		for start, end, record_signature, record_form_id in records(
				data, group_offset, group_size):
			if record_form_id != form_id:
				continue
			if record_signature != signature:
				raise ValueError(
					f"form {form_id:08X} already belongs to {record_signature.decode(errors='replace')}")
			target = (group_offset, group_size, start, end)
	if target:
		group_offset, group_size, start, end = target
		result = bytearray(data)
		delta = len(value) - (end - start)
		result[start:end] = value
		struct.pack_into("<I", result, group_offset + 4, group_size + delta)
		return bytes(result), False
	if group:
		group_offset, group_size, _ = group
		insert_at = group_offset + group_size
		for start, _, _, record_form_id in records(data, group_offset, group_size):
			if record_form_id > form_id:
				insert_at = start
				break
		result = bytearray(data)
		result[insert_at:insert_at] = value
		struct.pack_into("<I", result, group_offset + 4, group_size + len(value))
		return bytes(result), True
	new_group = b"GRUP" + struct.pack("<I", 24 + len(value)) + signature \
		+ struct.pack("<iHHI", 0, 0, 0, 0) + value
	return data + new_group, True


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


def record_count(data):
	return sum(1 for group_offset, group_size, _ in top_groups(data)
		for _ in records(data, group_offset, group_size))


def replace_values(values, replacements):
	seen = set()
	result = []
	for name, value in values:
		if name in replacements:
			value = replacements[name]
			seen.add(name)
		result.append((name, value))
	missing = set(replacements) - seen
	if missing:
		raise ValueError(f"donor is missing subrecords: {sorted(missing)}")
	return result


def rewrite(data):
	count_offset, _ = header_fields(data)
	header_count = struct.unpack_from("<I", data, count_offset)[0]
	actual_count = record_count(data)
	if header_count != actual_count:
		raise ValueError(f"TES4 record count is {header_count}, parsed {actual_count}")
	bptd = replace_values(subrecords(find_record(data, b"BPTD", DONOR_BPTD_ID)), {
		b"EDID": b"DrvHopperBodyPartData\0",
		b"MODL": SKELETON,
		b"BPTN": b"Hopper\0",
	})
	crea = replace_values(subrecords(find_record(data, b"CREA", DONOR_CREA_ID)), {
		b"EDID": b"DrvHopper\0",
		b"FULL": b"Hopper\0",
		b"OBND": struct.pack("<6h", *BOUNDS),
		b"MODL": SKELETON,
		b"NIFZ": BODY,
		b"PNAM": struct.pack("<I", BPTD_ID),
	})
	for name in {b"SPLO", b"DEST", b"DSTD", b"DSTF", b"SCRI", b"PKID",
			b"ZNAM", b"LNAM", b"CNAM"}:
		if any(subrecord_name == name for subrecord_name, _ in crea):
			raise ValueError(f"unsafe donor subrecord {name.decode()} survived")
	data, _ = rewrite_record(data, b"BPTD", BPTD_ID,
		build_record(b"BPTD", BPTD_ID, bptd))
	data, _ = rewrite_record(data, b"CREA", CREA_ID,
		build_record(b"CREA", CREA_ID, crea))
	count_offset, next_id_offset = header_fields(data)
	struct.pack_into("<I", data := bytearray(data), count_offset, record_count(data))
	next_id = struct.unpack_from("<I", data, next_id_offset)[0]
	struct.pack_into("<I", data, next_id_offset, max(next_id, 0x0B27))
	return bytes(data)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	args = parser.parse_args()
	path = Path(args.esp)
	output = rewrite(path.read_bytes())
	path.write_bytes(output)
	print(f"{path}: BPTD {BPTD_ID:08X}, CREA {CREA_ID:08X}")


if __name__ == "__main__":
	main()
