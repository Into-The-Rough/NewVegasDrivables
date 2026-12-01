import argparse
import struct
import sys
from pathlib import Path

#kf 20.2.0.7 sequence names live in the header string table as u32-length-prefixed
#entries referenced by index, so shortening one entry needs no other fixups
def rename(data, old, new):
	needle = struct.pack("<I", len(old)) + old.encode("ascii")
	count = data.count(needle)
	if count != 1:
		raise ValueError(f"expected one occurrence of {old!r}, found {count}")
	at = data.index(needle)
	repl = struct.pack("<I", len(new)) + new.encode("ascii")
	return data[:at] + repl + data[at + len(needle):]


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--old", required=True)
	parser.add_argument("--new", required=True)
	args = parser.parse_args()
	if len(args.new) > len(args.old):
		raise ValueError("new name must not be longer than the old")
	data = Path(args.input).read_bytes()
	out = Path(args.output)
	out.parent.mkdir(parents=True, exist_ok=True)
	out.write_bytes(rename(data, args.old, args.new))
	print(f"{out.name}: {args.old} -> {args.new}")


if __name__ == "__main__":
	main()
