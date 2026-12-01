#!/usr/bin/env python3
"""Add or update the Hotrod's dedicated parked collision proxy record."""

import argparse
import struct
from pathlib import Path

from add_truck_flatbed_parked_proxy import header_record_count, rewrite


FORM_ID = 0x01000B1C
EDID = b"DrvHotrodParkedProxy\0"
OBND = struct.pack("<6h", -77, -112, 0, 77, 138, 105)
MODL = b"drivables\\hotrod\\hotrod_parkedproxy.nif\0"


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	args = parser.parse_args()
	path = Path(args.esp)
	updated = bytearray(rewrite(path.read_bytes(), FORM_ID, EDID, OBND, MODL))
	count_offset = header_record_count(updated)
	next_id = struct.unpack_from("<I", updated, count_offset + 4)[0]
	struct.pack_into("<I", updated, count_offset + 4, max(next_id, 0x0B1D))
	path.write_bytes(updated)
	print(f"{path}: CONT {FORM_ID:08X} -> {EDID[:-1].decode()}")


if __name__ == "__main__":
	main()
