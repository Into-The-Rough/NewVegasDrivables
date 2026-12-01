#!/usr/bin/env python3
"""Pull vanilla textures out of the game archives for Blender previews."""

import argparse
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bsa_archive import BSAReader


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--bsa", required=True, action="append",
		help="texture archive, repeat for Textures2")
	parser.add_argument("--output", required=True)
	parser.add_argument("paths", nargs="+")
	args = parser.parse_args()
	archives = []
	for bsa in args.bsa:
		archives.append(BSAReader(bsa))
		sibling = bsa.replace("Textures.bsa", "Textures2.bsa")
		if sibling != bsa and os.path.isfile(sibling):
			archives.append(BSAReader(sibling))
	os.makedirs(args.output, exist_ok=True)
	for path in args.paths:
		data = next((archive.extract(path) for archive in archives if archive.has_file(path)), None)
		if data is None:
			raise SystemExit(f"{path} is not in the supplied archives")
		target = Path(args.output) / os.path.basename(path)
		target.write_bytes(data)
		print(f"{path} -> {target} ({len(data)} bytes)")


if __name__ == "__main__":
	main()
