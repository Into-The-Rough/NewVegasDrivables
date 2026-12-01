import argparse
import hashlib
import struct
import zlib
from pathlib import Path


TRUCK_ENTRY = (
	0x359C1429,
	0x4C1C9,
	720081,
	"062070c268352b5d961d38f52a6e38e146c4cbae4a3ec979cccfc990cff67a53",
)
TIRE_ENTRY = (
	0x4AABA89,
	0x47C9,
	36948,
	"e4f8d7afa54dcb9718cb4377f710ccfd94373488c632f5d4f822b49c282c2fcc",
)


def extract(stream, entry, label):
	offset, stored_size, expected_size, expected_sha256 = entry
	stream.seek(offset)
	stored = stream.read(stored_size)
	if len(stored) != stored_size:
		raise RuntimeError(f"{label} entry is truncated")
	uncompressed_size = struct.unpack_from("<I", stored)[0]
	if uncompressed_size != expected_size:
		raise RuntimeError(f"unexpected {label} size {uncompressed_size}")
	data = zlib.decompress(stored[4:])
	digest = hashlib.sha256(data).hexdigest()
	if len(data) != expected_size or digest != expected_sha256:
		raise RuntimeError(f"{label} source mismatch {len(data)} bytes {digest}")
	return data, digest


def write(path, data, digest):
	path = Path(path)
	path.parent.mkdir(parents=True, exist_ok=True)
	path.write_bytes(data)
	print(f"wrote {path} ({len(data)} bytes, {digest})")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--bsa", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--tire-output", required=True)
	args = parser.parse_args()
	bsa = Path(args.bsa)
	with bsa.open("rb") as stream:
		if stream.read(4) != b"BSA\0":
			raise RuntimeError(f"{bsa} is not a BSA")
		version = struct.unpack("<I", stream.read(4))[0]
		if version != 104:
			raise RuntimeError(f"unexpected BSA version {version}")
		truck, truck_digest = extract(stream, TRUCK_ENTRY, "TruckFlatbed")
		tire, tire_digest = extract(stream, TIRE_ENTRY, "Tire04")
	write(args.output, truck, truck_digest)
	write(args.tire_output, tire, tire_digest)


if __name__ == "__main__":
	main()
