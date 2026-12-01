#!/usr/bin/env python3

import argparse
import struct
import zlib
from pathlib import Path


CREA_ID = 0x01000B47
DONOR_ID = 0x0015AD16
DONOR_ORDER = ["EDID", "OBND", "FULL", "MODL", "SPLO", "SPLO", "SPLO", "EAMT",
	"NIFZ", "NIFT", "ACBS", "INAM", "VTCK", "CNTO", "CNTO", "CNTO", "CNTO",
	"CNTO", "AIDT", "PKID", "PKID", "KFFZ", "DATA", "RNAM", "ZNAM", "PNAM",
	"TNAM", "BNAM", "WNAM", "NAM4", "NAM5", "CSCR", "LNAM"]
STRIPPED = {b"INAM", b"VTCK", b"CNTO", b"PKID", b"ZNAM", b"CSCR", b"LNAM"}
KEPT_ORDER = [name for name in DONOR_ORDER if name.encode() not in STRIPPED]
DEFAULT_ESM = "/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm"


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
			raise ValueError("unexpected nested top-level group")
		size = struct.unpack_from("<I", data, offset + 4)[0]
		record_end = offset + 24 + size
		if record_end > end:
			raise ValueError(f"invalid record size at 0x{offset:X}")
		yield offset, record_end, data[offset:offset + 4], \
			struct.unpack_from("<I", data, offset + 12)[0]
		offset = record_end


def build_record(signature, form_id, values):
	body = b"".join(name + struct.pack("<H", len(value)) + value
		for name, value in values)
	return signature + struct.pack("<IIIIHH", len(body), 0, form_id, 0, 0x0F, 0) + body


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


def masters(data):
	end = 24 + struct.unpack_from("<I", data, 4)[0]
	result = []
	offset = 24
	while offset < end:
		name = data[offset:offset + 4]
		size = struct.unpack_from("<H", data, offset + 4)[0]
		if name == b"MAST":
			result.append(data[offset + 6:offset + 6 + size])
		offset += 6 + size
	return result


def donor_from_esm(path):
	with open(path, "rb") as source:
		head = source.read(24)
		if head[:4] != b"TES4":
			raise ValueError("esm is missing its TES4 header")
		source.seek(24 + struct.unpack_from("<I", head, 4)[0])
		while True:
			group = source.read(24)
			if len(group) < 24:
				raise ValueError("esm has no CREA top group")
			if group[:4] != b"GRUP":
				raise ValueError("esm top-level walk desynced")
			size = struct.unpack_from("<I", group, 4)[0]
			if group[8:12] == b"CREA" and struct.unpack_from("<i", group, 12)[0] == 0:
				body = source.read(size - 24)
				break
			source.seek(size - 24, 1)
	offset = 0
	while offset < len(body):
		record_size, flags, form_id = struct.unpack_from("<III", body, offset + 4)
		if form_id == DONOR_ID:
			if body[offset:offset + 4] != b"CREA":
				raise ValueError(f"donor {DONOR_ID:08X} is not a CREA record")
			payload = body[offset + 24:offset + 24 + record_size]
			if flags & 0x00040000:
				expected = struct.unpack_from("<I", payload, 0)[0]
				payload = zlib.decompress(payload[4:])
				if len(payload) != expected:
					raise ValueError("donor decompressed size mismatch")
			return subrecords(b"CREA" + struct.pack("<IIIIHH",
				len(payload), 0, DONOR_ID, 0, 0x0F, 0) + payload)
		offset += 24 + record_size
	raise ValueError(f"CREA {DONOR_ID:08X} is missing from the esm")


def build_values(donor):
	if [name.decode() for name, _ in donor] != DONOR_ORDER:
		raise ValueError("donor subrecord layout changed")
	result = []
	for name, value in donor:
		if name in STRIPPED:
			continue
		if name == b"EDID":
			value = b"DrvCombatTarget\0"
		elif name == b"FULL":
			value = b"Vehicle\0"
		elif name == b"ACBS":
			if len(value) != 24:
				raise ValueError("donor ACBS layout changed")
			flags = struct.unpack_from("<I", value, 0)[0] | 0x02	#essential, cannot die
			value = struct.pack("<I", flags) + value[4:]
		elif name == b"DATA":
			if len(value) != 17 or value[0] != 0x06:
				raise ValueError("donor DATA layout changed")
			if struct.unpack_from("<I", value, 4)[0] != 4500:
				raise ValueError("donor health changed")
			value = value[:4] + struct.pack("<I", 30000) + value[8:]
		elif name == b"AIDT":
			if len(value) != 20:
				raise ValueError("donor AIDT layout changed")
			value = b"\0" + value[1:]
		result.append((name, value))
	return result


def rewrite(data, donor):
	count_offset, next_id_offset = header_fields(data)
	if struct.unpack_from("<I", data, count_offset)[0] != record_count(data):
		raise ValueError("TES4 record count is already wrong")
	if b"FalloutNV.esm\0" not in masters(data):
		raise ValueError("esp does not have FalloutNV.esm as a master")
	groups = list(top_groups(data))
	for group_offset, group_size, _ in groups:
		for _, _, _, form_id in records(data, group_offset, group_size):
			if form_id == CREA_ID:
				raise ValueError(f"form {CREA_ID:08X} is already taken")
	group_offset, group_size, _ = next(
		entry for entry in groups if entry[2] == b"CREA")
	value = build_record(b"CREA", CREA_ID, build_values(donor))
	insert_at = group_offset + group_size
	for start, _, _, form_id in records(data, group_offset, group_size):
		if form_id > CREA_ID:
			insert_at = start
			break
	result = bytearray(data)
	result[insert_at:insert_at] = value
	struct.pack_into("<I", result, group_offset + 4, group_size + len(value))
	struct.pack_into("<I", result, count_offset, record_count(result))
	next_id = struct.unpack_from("<I", result, next_id_offset)[0]
	struct.pack_into("<I", result, next_id_offset, max(next_id, 0x0B49))
	return bytes(result), len(value)


def validate(data):
	count_offset, _ = header_fields(data)
	if struct.unpack_from("<I", data, count_offset)[0] != record_count(data):
		raise ValueError("TES4 record count does not match")
	offset = 24 + struct.unpack_from("<I", data, 4)[0]
	for group_offset, group_size, _ in top_groups(data):
		if group_offset != offset:
			raise ValueError("group walk desynced")
		record_offset = group_offset + 24
		for start, end, _, _ in records(data, group_offset, group_size):
			if start != record_offset:
				raise ValueError("record walk desynced")
			record_offset = end
		if record_offset != group_offset + group_size:
			raise ValueError(f"GRUP size mismatch at 0x{group_offset:X}")
		offset += group_size
	if offset != len(data):
		raise ValueError("trailing bytes after the last group")
	for group_offset, group_size, signature in top_groups(data):
		if signature != b"CREA":
			continue
		for start, end, _, form_id in records(data, group_offset, group_size):
			if form_id != CREA_ID:
				continue
			values = subrecords(data[start:end])
			hardened = dict(values).get(b"MODL") == b"Drivables\\CombatTarget\\skeleton.nif\0"
			expected_order = [name for name in KEPT_ORDER if not hardened or name != "NIFT"]
			if [name.decode() for name, _ in values] != expected_order:
				raise ValueError("new record subrecord order is wrong")
			mapping = dict(values)
			if mapping[b"EDID"] != b"DrvCombatTarget\0" \
					or mapping[b"FULL"] != b"Vehicle\0" \
					or struct.unpack_from("<I", mapping[b"DATA"], 4)[0] != 30000 \
					or not (struct.unpack_from("<I", mapping[b"ACBS"], 0)[0] & 0x02) \
					or mapping[b"AIDT"][0] != 0 \
					or mapping[b"PNAM"] != struct.pack("<I", 0x01000B61 if hardened else 0x00017F2C):
				raise ValueError("new record content is wrong")
			return values
	raise ValueError(f"CREA {CREA_ID:08X} is missing after rewrite")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	parser.add_argument("--esm", default=DEFAULT_ESM)
	args = parser.parse_args()
	path = Path(args.esp)
	data = path.read_bytes()
	output, record_size = rewrite(data, donor_from_esm(args.esm))
	values = validate(output)
	path.write_bytes(output)
	names = " ".join(name.decode() for name, _ in values)
	print(f"{path}: CREA {CREA_ID:08X} ({record_size} bytes, "
		f"esp {len(data)} -> {len(output)})")
	print(f"subrecords: {names}")


if __name__ == "__main__":
	main()
