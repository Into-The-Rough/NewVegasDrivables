#!/usr/bin/env python3
import argparse
import struct
from pathlib import Path


NORMAL = b"decals\\decalflatnormal.dds\0"
RECORDS = (
	(0x01000B20, b"DrvTyreSkidTXST\0", b"drivables\\effects\\tyre_skid_d.dds\0"),
	(0x01000B4F, b"DrvTyreChurnTXST\0", b"drivables\\effects\\tyre_churn_d.dds\0"),
)


def pack_subrecord(name, value):
	return name + struct.pack("<H", len(value)) + value


def build_record(form_id, editor_id, texture):
	decal = struct.pack("<7fBB2x4B", 9.0, 24.0, 60.0, 900.0,
		48.0, 0.0, 0.0, 0, 6, 255, 255, 255, 255)
	body = b"".join(pack_subrecord(name, value) for name, value in (
		(b"EDID", editor_id),
		(b"OBND", b"\0" * 12),
		(b"TX00", texture),
		(b"TX01", NORMAL),
		(b"DODT", decal),
		(b"DNAM", b"\1\0"),
	))
	return b"TXST" + struct.pack("<IIIIHH", len(body), 0, form_id, 0, 0x0F, 0) + body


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


def upsert_record(data, form_id, record):
	groups = list(top_groups(data))
	txst_group = next((group for group in groups if group[2] == b"TXST"), None)
	target = None
	for group_offset, group_size, _ in groups:
		for start, end, signature, candidate_id in records(data, group_offset, group_size):
			if candidate_id != form_id:
				continue
			if signature != b"TXST":
				raise ValueError(f"form ID {form_id:08X} is already a {signature.decode(errors='replace')}")
			target = (start, end)

	result = bytearray(data)
	inserted = target is None
	if target:
		start, end = target
		delta = len(record) - (end - start)
		result[start:end] = record
		if not txst_group:
			raise ValueError("TXST record is outside the TXST group")
		struct.pack_into("<I", result, txst_group[0] + 4, txst_group[1] + delta)
	elif txst_group:
		group_offset, group_size, _ = txst_group
		insert_at = group_offset + group_size
		for start, _, _, candidate_id in records(data, group_offset, group_size):
			if candidate_id > form_id:
				insert_at = start
				break
		result[insert_at:insert_at] = record
		struct.pack_into("<I", result, group_offset + 4, group_size + len(record))
	else:
		group = b"GRUP" + struct.pack("<I", 24 + len(record)) + b"TXST" \
			+ struct.pack("<iHHI", 0, 0, 0, 0) + record
		result.extend(group)

	return bytes(result), inserted


def rewrite(data):
	inserted = 0
	for form_id, editor_id, texture in RECORDS:
		data, was_inserted = upsert_record(
			data, form_id, build_record(form_id, editor_id, texture))
		inserted += int(was_inserted)
	result = bytearray(data)
	count_offset, next_id_offset = header_fields(result)
	if inserted:
		count = struct.unpack_from("<I", result, count_offset)[0]
		struct.pack_into("<I", result, count_offset, count + inserted)
	next_id = struct.unpack_from("<I", result, next_id_offset)[0]
	struct.pack_into("<I", result, next_id_offset, max(next_id, 0x0B50))
	return bytes(result)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	args = parser.parse_args()
	path = Path(args.esp)
	path.write_bytes(rewrite(path.read_bytes()))
	print(f"{path}: tyre skid and churn texture sets ready")


if __name__ == "__main__":
	main()
