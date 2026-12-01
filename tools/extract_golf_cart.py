import argparse
import hashlib
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from extract_patrol_car import bsa_entries, extract


FILES = {
	"meshes\\vehicles\\nv_golfcart_01.nif": (
		"NV_GolfCart_01.nif",
		"4da4eade91e96209d53b124fdc75878c88107b622ffebd6d5f5a6a5491283a45",
	),
	"meshes\\vehicles\\nv_golfcart_03.nif": (
		"NV_GolfCart_03.nif",
		"218d9c69523ed338e12a06610ec3b2667f17d89066a0c58e212e575e98d67d51",
	),
}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--bsa", required=True)
	parser.add_argument("--output-dir", required=True)
	args = parser.parse_args()
	data = Path(args.bsa).read_bytes()
	entries, flags = bsa_entries(data)
	out_dir = Path(args.output_dir)
	out_dir.mkdir(parents=True, exist_ok=True)
	for want, (out_name, expected) in FILES.items():
		blob = extract(data, entries, flags, want)
		digest = hashlib.sha256(blob).hexdigest()
		if digest != expected:
			raise RuntimeError(f"{want} source mismatch {len(blob)} bytes {digest}")
		target = out_dir / out_name
		target.write_bytes(blob)
		print(f"wrote {target} ({len(blob)} bytes, {digest})")


if __name__ == "__main__":
	main()
