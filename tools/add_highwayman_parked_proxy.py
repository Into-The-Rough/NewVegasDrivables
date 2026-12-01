#!/usr/bin/env python3
"""Add or update the Highwayman's dedicated parked collision proxy record."""

import argparse
import struct
from pathlib import Path

from add_truck_flatbed_parked_proxy import rewrite


FORM_ID = 0x01000B0F
EDID = b"DrvHighwaymanParkedProxy\0"
OBND = struct.pack("<6h", -88, -253, 0, 88, 189, 123)
MODL = b"drivables\\highwayman\\highwayman_parkedproxy.nif\0"


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("esp", nargs="?", default="dist/New Vegas Drivables.esm")
	args = parser.parse_args()
	path = Path(args.esp)
	updated = rewrite(path.read_bytes(), FORM_ID, EDID, OBND, MODL)
	path.write_bytes(updated)
	print(f"{path}: CONT {FORM_ID:08X} -> {EDID[:-1].decode()}")


if __name__ == "__main__":
	main()
