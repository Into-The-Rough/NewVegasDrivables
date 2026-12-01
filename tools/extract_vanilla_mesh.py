#!/usr/bin/env python3
"""Extract one model from a vanilla BSA, checking its digest when one is given."""
import argparse
import hashlib
from pathlib import Path

from bsa_archive import BSAReader


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--bsa", required=True)
	parser.add_argument("--path", required=True, help="archive path such as meshes\\vehicles\\truckarmy02static.nif")
	parser.add_argument("--output", required=True)
	parser.add_argument("--sha256")
	args = parser.parse_args()
	archive = BSAReader(args.bsa)
	key = args.path.replace("/", "\\").lower()
	if not archive.has_file(key):
		raise SystemExit(f"{args.path} is not in {args.bsa}")
	data = archive.extract(key)
	digest = hashlib.sha256(data).hexdigest()
	if args.sha256 and digest != args.sha256:
		raise SystemExit(f"{args.path} digest {digest} does not match {args.sha256}")
	output = Path(args.output)
	output.parent.mkdir(parents=True, exist_ok=True)
	output.write_bytes(data)
	print(f"wrote {output} ({len(data)} bytes, {digest})")


if __name__ == "__main__":
	main()
