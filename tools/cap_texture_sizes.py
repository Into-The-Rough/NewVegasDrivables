#!/usr/bin/env python3
"""Shipped texture size limits. A texture over its class limit loses its largest mip levels, the levels kept are the
bytes it already carried, nothing is recompressed."""

import argparse
import fnmatch
import shutil
import struct
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
TEXTURES = ROOT / "mod/textures"
DEPLOYED = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables/textures")
#first match wins, None leaves a class alone. a path is relative to the textures folder, lower case, forward slashes
#the 640-unit sail and the close-up tandem frame each share one atlas
RULES = (
	*((f"drivables/hang_glider_sail{livery}{suffix}.dds", 2048)
		for livery in ("", "_brotherhood", "_legion", "_ncr") for suffix in ("", "_n")),
	("drivables/tandem/tandem_d.dds", 2048),
	("drivables/hoverbike_instruments/*", 2048),
	("drivables/hap_horse/*", 2048),
	("drivables/crowd/*", 2048),
	("drivables/horde/*", 2048),
	("drivables/interface/*", None),
	("drivables/clutter/*", None),
	("drivables/effects/*", None),
	("drivables/dirt/*", None),
	("drivables/repconn_arena/*", None),
	("drivables/loading/*", None),
	("drivables/parachute*", None),
	("drivables/*", 1024),
)
BLOCK_BYTES = {b"DXT1": 8, b"DXT3": 16, b"DXT5": 16}
HEADER = 128


def limit_of(relative):
	path = relative.lower().replace("\\", "/")
	for pattern, limit in RULES:
		if fnmatch.fnmatchcase(path, pattern):
			return limit
	return None


def level_bytes(width, height, block):
	return max(1, (width + 3) // 4) * max(1, (height + 3) // 4) * block


class Unsupported(Exception):
	pass


def read_header(data):
	if len(data) < HEADER or data[:4] != b"DDS ":
		raise Unsupported("not a dds file")
	height, width = struct.unpack_from("<II", data, 12)
	mips = max(1, struct.unpack_from("<I", data, 28)[0])
	flags, fourcc = struct.unpack_from("<I4s", data, 80)
	caps2 = struct.unpack_from("<I", data, 112)[0]
	return width, height, mips, fourcc if flags & 4 else None, caps2


def capped(data, limit):
	"""The file with every mip level larger than limit removed, or None when it is already within it."""
	width, height, mips, fourcc, caps2 = read_header(data)
	if max(width, height) <= limit:
		return None
	if fourcc not in BLOCK_BYTES:
		raise Unsupported("not block compressed")
	if caps2 & 0xFE00:
		raise Unsupported("cube or volume texture")
	block = BLOCK_BYTES[fourcc]
	sizes, w, h = [], width, height
	for _ in range(mips):
		sizes.append((w, h, level_bytes(w, h, block)))
		w, h = max(1, w // 2), max(1, h // 2)
	if HEADER + sum(size for _, _, size in sizes) != len(data):
		raise Unsupported("mip chain does not add up to the file size")
	drop = 0
	while drop < mips and max(sizes[drop][0], sizes[drop][1]) > limit:
		drop += 1
	if drop >= mips:
		raise Unsupported("no mip level within the limit")
	keep_width, keep_height, keep_bytes = sizes[drop]
	header = bytearray(data[:HEADER])
	struct.pack_into("<II", header, 12, keep_height, keep_width)
	struct.pack_into("<I", header, 20, keep_bytes)
	struct.pack_into("<I", header, 28, mips - drop)
	return bytes(header) + data[HEADER + sum(size for _, _, size in sizes[:drop]):]


def survey(root=TEXTURES):
	"""(relative path, limit, width, height) of every texture over its class limit."""
	over = []
	for path in sorted(root.rglob("*.dds")):
		relative = path.relative_to(root).as_posix()
		limit = limit_of(relative)
		if limit is None:
			continue
		with path.open("rb") as handle:
			head = handle.read(HEADER)
		if len(head) < HEADER or head[:4] != b"DDS ":
			continue
		height, width = struct.unpack_from("<II", head, 12)
		if max(width, height) > limit:
			over.append((relative, limit, width, height))
	return over


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--apply", action="store_true", help="rewrite the textures over their limit")
	parser.add_argument("--backup", type=Path, help="folder that receives each original before it is rewritten")
	parser.add_argument("--deploy", action="store_true", help="copy each rewritten texture to the deployed mod folder")
	args = parser.parse_args()
	over = survey()
	before = after = 0
	failed = []
	for relative, limit, width, height in over:
		path = TEXTURES / relative
		data = path.read_bytes()
		try:
			result = capped(data, limit)
		except Unsupported as reason:
			failed.append(f"{relative}: {reason}")
			continue
		before += len(data)
		after += len(result)
		print(f"{relative}: {width}x{height} over {limit}, {len(data) >> 10} KB to {len(result) >> 10} KB")
		if not args.apply:
			continue
		if args.backup:
			saved = args.backup / relative
			#an original already saved is never replaced by a later, smaller file
			if not saved.exists():
				saved.parent.mkdir(parents=True, exist_ok=True)
				shutil.copy2(path, saved)
		path.write_bytes(result)
		if args.deploy:
			target = DEPLOYED / relative
			target.parent.mkdir(parents=True, exist_ok=True)
			shutil.copy2(path, target)
	verb = "rewrote" if args.apply else "would rewrite"
	print(f"{verb} {len(over) - len(failed)} textures, {before >> 20} MB to {after >> 20} MB")
	for line in failed:
		print(f"left alone: {line}", file=sys.stderr)
	return 1 if failed else 0


if __name__ == "__main__":
	sys.exit(main())
