import argparse
import hashlib
from pathlib import Path

from extract_patrol_car import bsa_entries, extract


FILES = {
	"meshes\\characters\\_male\\skeleton.nif": (
		"vanilla_skeleton.nif",
		"c6667dd94fd10392f851f748438b7c69c0d2cb407448becae6431d5ed1994c4c",
	),
	"meshes\\armor\\vaultsuit\\m\\outfit.nif": (
		"vanilla_vaultsuit.nif",
		"bf8f2b4aa6f4d80f1510ee25ffeeb8cad9d87f61655d3cd721a771ee1529de4b",
	),
	"meshes\\characters\\_male\\locomotion\\mtidle.kf": (
		"vanilla_mtidle.kf",
		"67b4ca3474800f76fadb663762066a94aa9b19bf5f677894c26f00811caa203a",
	),
}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--bsa", required=True)
	parser.add_argument("--output-dir", required=True)
	args = parser.parse_args()
	data = Path(args.bsa).read_bytes()
	entries, flags = bsa_entries(data)
	output_dir = Path(args.output_dir)
	output_dir.mkdir(parents=True, exist_ok=True)
	for source, (name, expected) in FILES.items():
		blob = extract(data, entries, flags, source)
		digest = hashlib.sha256(blob).hexdigest()
		if digest != expected:
			raise RuntimeError(f"{source} source mismatch {len(blob)} bytes {digest}")
		output = output_dir / name
		output.write_bytes(blob)
		print(f"wrote {output} ({len(blob)} bytes, {digest})")


if __name__ == "__main__":
	main()
