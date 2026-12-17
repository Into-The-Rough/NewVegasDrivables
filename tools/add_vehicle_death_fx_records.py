#!/usr/bin/env python3

import argparse
import struct
from pathlib import Path


BLAST_ID = 0x01000B39
FIRE_ID = 0x01000B3A


def subrecord(name, value):
	return name + struct.pack("<H", len(value)) + value


def explosion_data(model, light=0, sound_high=0, sound_low=0, radius=0.0,
		force=0.0, damage=0.0, flags=2, is_radius=0.0, impact_data=0,
		image_space=0):
	data = struct.pack("<fffIIIfIIfffB3x",
		force, damage, radius, light, sound_high, flags, is_radius, impact_data, sound_low,
		0.0, 0.0, 0.0, 0)
	parts = [
		subrecord(b"EDID", model[0]),
		subrecord(b"OBND", b"\0" * 12),
		subrecord(b"MODL", model[1]),
	]
	if image_space:
		parts.append(subrecord(b"MNAM", struct.pack("<I", image_space)))
	parts.append(subrecord(b"DATA", data))
	return b"".join(parts)


def record(form_id, body):
	return b"EXPL" + struct.pack("<IIIIHH", len(body), 0, form_id, 0, 15, 0) + body


def records():
	blast = explosion_data(
		(b"DrvVehicleDeathBlast\0", b"drivables\\effects\\vehicle_death_blast.nif\0"),
		0x00014BFF, 0x0001BD5F, 0x0001BD60, 768.0,
		50.0, 100.0, 0x0B, 1800.0, 0x000A9D71, 0x00019CED)
	fire = explosion_data(
		(b"DrvVehicleWreckFire\0", b"drivables\\effects\\vehicle_wreck_fire.nif\0"),
		0, 0, 0, 256.0)
	return ((BLAST_ID, record(BLAST_ID, blast)), (FIRE_ID, record(FIRE_ID, fire)))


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


def groups(data):
	offset = 24 + struct.unpack_from("<I", data, 4)[0]
	while offset < len(data):
		if data[offset:offset + 4] != b"GRUP":
			raise ValueError(f"expected top-level GRUP at 0x{offset:X}")
		size = struct.unpack_from("<I", data, offset + 4)[0]
		if size < 24 or offset + size > len(data):
			raise ValueError(f"invalid GRUP size at 0x{offset:X}")
		yield offset, size, data[offset + 8:offset + 12]
		offset += size


def group_records(data, group_offset, group_size):
	offset = group_offset + 24
	end = group_offset + group_size
	while offset < end:
		size = struct.unpack_from("<I", data, offset + 4)[0]
		record_end = offset + 24 + size
		if record_end > end:
			raise ValueError(f"invalid record size at 0x{offset:X}")
		yield offset, record_end, data[offset:offset + 4], struct.unpack_from("<I", data, offset + 12)[0]
		offset = record_end


def rewrite(data):
	result = bytearray(data)
	expl_group = next((group for group in groups(data) if group[2] == b"EXPL"), None)
	new_records = records()
	if expl_group:
		group_offset, group_size, _ = expl_group
		existing = {form_id for _, _, _, form_id in group_records(data, group_offset, group_size)}
		if existing & {BLAST_ID, FIRE_ID}:
			raise ValueError("vehicle death FX records already exist")
		insert_at = group_offset + group_size
		payload = b"".join(value for _, value in new_records)
		result[insert_at:insert_at] = payload
		struct.pack_into("<I", result, group_offset + 4, group_size + len(payload))
	else:
		payload = b"".join(value for _, value in new_records)
		result.extend(b"GRUP" + struct.pack("<I", 24 + len(payload)) + b"EXPL"
			+ struct.pack("<iHHI", 0, 0, 0, 0) + payload)

	count_offset, next_id_offset = header_fields(result)
	count = struct.unpack_from("<I", result, count_offset)[0]
	struct.pack_into("<I", result, count_offset, count + len(new_records))
	struct.pack_into("<I", result, next_id_offset, max(
		struct.unpack_from("<I", result, next_id_offset)[0], 0x0B3B))
	return bytes(result)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	args = parser.parse_args()
	path = Path(args.esp)
	path.write_bytes(rewrite(path.read_bytes()))
	print(f"{path}: EXPL {BLAST_ID:08X}, {FIRE_ID:08X}")


if __name__ == "__main__":
	main()
