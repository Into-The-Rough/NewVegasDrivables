#!/usr/bin/env python3
import argparse
import struct
from pathlib import Path

from add_stunt_ramp import header_fields, pack_subrecord, records, top_groups


FORM_ID = 0x01000B1D
EDITOR_ID = b"DrvWheelchairBodyIdle\0"
MODEL = b"Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvWheelchairRider.kf\0"


def build_record():
	body = b"".join(pack_subrecord(name, value) for name, value in (
		(b"EDID", EDITOR_ID),
		(b"MODL", MODEL),
		(b"ANAM", b"\0" * 8),
		(b"DATA", struct.pack("<BBBBHBB", 0x47, 0, 0, 0, 0, 1, 0)),
	))
	return b"IDLE" + struct.pack("<IIIIHH", len(body), 0, FORM_ID, 0, 0x0F, 0) + body


def rewrite(data):
	groups = list(top_groups(data))
	idle_group = next((group for group in groups if group[2] == b"IDLE"), None)
	target = None
	for group_offset, group_size, _ in groups:
		for start, end, signature, form_id in records(data, group_offset, group_size):
			if form_id != FORM_ID:
				continue
			if signature != b"IDLE":
				raise ValueError(
					f"form ID {FORM_ID:08X} is already a {signature.decode(errors='replace')}")
			target = start, end
	if target is None and EDITOR_ID in data:
		raise ValueError("wheelchair body idle EDID already belongs to another form")

	record = build_record()
	result = bytearray(data)
	inserted = target is None
	if target:
		start, end = target
		delta = len(record) - (end - start)
		result[start:end] = record
		if idle_group is None:
			raise ValueError("wheelchair body idle is outside the IDLE group")
		struct.pack_into("<I", result, idle_group[0] + 4, idle_group[1] + delta)
	elif idle_group:
		group_offset, group_size, _ = idle_group
		insert_at = group_offset + group_size
		for start, _, _, form_id in records(data, group_offset, group_size):
			if form_id > FORM_ID:
				insert_at = start
				break
		result[insert_at:insert_at] = record
		struct.pack_into("<I", result, group_offset + 4, group_size + len(record))
	else:
		group = (
			b"GRUP" + struct.pack("<I", 24 + len(record)) + b"IDLE"
			+ struct.pack("<iHHI", 0, 0, 0, 0) + record)
		result.extend(group)

	count_offset, next_id_offset = header_fields(result)
	if inserted:
		count = struct.unpack_from("<I", result, count_offset)[0]
		struct.pack_into("<I", result, count_offset, count + 1)
	next_id = struct.unpack_from("<I", result, next_id_offset)[0]
	struct.pack_into("<I", result, next_id_offset, max(next_id, 0x0B1E))
	return bytes(result)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	args = parser.parse_args()
	path = Path(args.esp)
	path.write_bytes(rewrite(path.read_bytes()))
	print(f"{path}: IDLE {FORM_ID:08X} -> {EDITOR_ID[:-1].decode()}")


if __name__ == "__main__":
	main()
