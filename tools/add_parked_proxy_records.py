#!/usr/bin/env python3

import argparse
import struct
from pathlib import Path

from add_corvega_parked_proxy import find_cont_group, parse_subrecords
from add_hoverbike_phys_proxy import EDID as HOVER_EDID
from add_hoverbike_phys_proxy import FORM_ID as HOVER_FORM_ID
from add_hoverbike_phys_proxy import MODL as HOVER_MODL
from add_hoverbike_phys_proxy import OBND as HOVER_OBND
from add_truck_flatbed_parked_proxy import header_record_count, rewrite


SPECS = (
	(0x01000B06, 0x01000B2E, b"DrvBuggyParkedProxy\0",
		b"drivables\\buggy\\buggy_parkedproxy.nif\0"),
	(0x01000B1F, 0x01000B2F, b"DrvBicycleParkedProxy\0",
		b"drivables\\bicycle\\bicycle_parkedproxy.nif\0"),
	(0x01000B1E, 0x01000B30, b"DrvMotorcycleParkedProxy\0",
		b"drivables\\motorcycle\\motorcycle_parkedproxy.nif\0"),
	(0x01000B09, 0x01000B31, b"DrvOldRustyCarParkedProxy\0",
		b"drivables\\old_rusty_car\\old_rusty_car_parkedproxy.nif\0"),
	(0x01000B0A, 0x01000B32, b"DrvBuggy736ParkedProxy\0",
		b"drivables\\buggy_736\\buggy_736_parkedproxy.nif\0"),
	(0x01000B12, 0x01000B33, b"DrvPatrolCarParkedProxy\0",
		b"drivables\\patrol_car\\patrol_car_parkedproxy.nif\0"),
	(0x01000B16, 0x01000B34, b"DrvGolfCartParkedProxy\0",
		b"drivables\\golf_cart\\golf_cart_parkedproxy.nif\0"),
	(0x01000B1A, 0x01000B35, b"DrvDeathCarParkedProxy\0",
		b"drivables\\death_car\\death_car_parkedproxy.nif\0"),
	(0x01000B36, 0x01000B37, b"DrvHoverBikeParkedProxy\0",
		b"drivables\\hoverbike\\hoverbike_parkedproxy.nif\0"),
)


def record_body(data, form_id):
	group_offset, group_size = find_cont_group(data)
	offset = group_offset + 24
	end = group_offset + group_size
	while offset < end:
		size = struct.unpack_from("<I", data, offset + 4)[0]
		record_end = offset + 24 + size
		if data[offset:offset + 4] == b"CONT" \
				and struct.unpack_from("<I", data, offset + 12)[0] == form_id:
			return data[offset + 24:record_end]
		offset = record_end
	raise ValueError(f"CONT {form_id:08X} is missing")


def source_bounds(data, form_id):
	values = [value for name, value in parse_subrecords(record_body(data, form_id))
		if name == b"OBND"]
	if len(values) != 1 or len(values[0]) != 12:
		raise ValueError(f"CONT {form_id:08X} has invalid bounds")
	return values[0]


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	args = parser.parse_args()
	path = Path(args.esp)
	data = rewrite(path.read_bytes(), HOVER_FORM_ID, HOVER_EDID, HOVER_OBND, HOVER_MODL)
	for source_id, target_id, edid, model in SPECS:
		bounds = source_bounds(data, source_id)
		data = rewrite(data, target_id, edid, bounds, model)
	next_id_offset = header_record_count(data) + 4
	next_id = struct.unpack_from("<I", data, next_id_offset)[0]
	if next_id < 0x0B38:
		data = bytearray(data)
		struct.pack_into("<I", data, next_id_offset, 0x0B38)
		data = bytes(data)
	path.write_bytes(data)
	print(f"{path}: {len(SPECS)} dedicated parked proxy records")


if __name__ == "__main__":
	main()
