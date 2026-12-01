import argparse
import hashlib
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from extract_patrol_car import bsa_entries, extract


FILES = {
	"meshes\\vehicles\\deathcar.nif": (
		"DeathCar.nif",
		"633cb39e7150880afd0e10568c6a314ebc51a1e6d34439286ed8798a8f1fd12c",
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
