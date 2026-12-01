#!/usr/bin/env python3
"""Shipped textures stay within their class limit, and a texture over it is cut down to mip levels it already carried."""
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import cap_texture_sizes as tool  # noqa: E402


def dds(width, height, mips, fourcc=b"DXT1", caps2=0):
	header = bytearray(128)
	header[:4] = b"DDS "
	struct.pack_into("<I", header, 4, 124)
	struct.pack_into("<II", header, 12, height, width)
	struct.pack_into("<I", header, 28, mips)
	struct.pack_into("<I", header, 76, 32)
	struct.pack_into("<I4s", header, 80, 4, fourcc)
	struct.pack_into("<I", header, 112, caps2)
	block = tool.BLOCK_BYTES[fourcc]
	body, w, h = b"", width, height
	for level in range(mips):
		size = tool.level_bytes(w, h, block)
		body += bytes([level + 1]) * size
		w, h = max(1, w // 2), max(1, h // 2)
	struct.pack_into("<I", header, 20, tool.level_bytes(width, height, block))
	return bytes(header) + body


def rules():
	assert tool.limit_of("drivables/highwayman_1_hulk_d.dds") == 1024, "a wreck is a vehicle texture"
	assert tool.limit_of("Drivables\\Motorcycle\\fallout_moto_n.dds") == 1024, "paths match whatever their case or slashes"
	assert tool.limit_of("drivables/hoverbike_instruments/panel_d.dds") == 2048, "gauges read from the seat keep 2K"
	assert tool.limit_of("drivables/hap_horse/horse_body_d.dds") == 2048
	assert tool.limit_of("drivables/hap_horse/sweat/black_d0_w0_i0_s1.dds") == 2048
	assert tool.limit_of("drivables/crowd/crowd_sheet_0.dds") == 2048
	assert tool.limit_of("drivables/horde/ghoul_sprites.dds") == 2048
	assert tool.limit_of("drivables/interface/dashboard/dial.dds") is None
	assert tool.limit_of("landscape/lod/mojaveoval/blocks/a.dds") is None
	assert tool.limit_of("interface/drivables/horsewheel/a.dds") is None


def cutting():
	source = dds(4096, 4096, 13)
	cut = tool.capped(source, 1024)
	width, height, mips, fourcc, _ = tool.read_header(cut)
	assert (width, height, mips, fourcc) == (1024, 1024, 11, b"DXT1")
	drop = tool.level_bytes(4096, 4096, 8) + tool.level_bytes(2048, 2048, 8)
	assert cut[128:] == source[128 + drop:], "the levels kept are the source's own bytes"
	assert cut[128] == 3, "the first level kept is the source's third"
	assert struct.unpack_from("<I", cut, 20)[0] == tool.level_bytes(1024, 1024, 8)
	assert tool.capped(cut, 1024) is None, "a texture within its limit is left alone"
	wide = tool.capped(dds(4096, 2048, 13, b"DXT5"), 2048)
	assert tool.read_header(wide)[:3] == (2048, 1024, 12)
	for broken, why in ((dds(4096, 4096, 1), "no smaller level to keep"), (dds(4096, 4096, 13, caps2=0x200), "a cube map"),
		(dds(4096, 4096, 13)[:-8], "a truncated file")):
		try:
			tool.capped(broken, 1024)
		except tool.Unsupported:
			continue
		raise AssertionError(f"{why} was rewritten")


def shipped():
	over = tool.survey()
	lines = "\n".join(f"  {path}: {width}x{height} over {limit}" for path, limit, width, height in over[:20])
	assert not over, (f"{len(over)} shipped textures are over their size limit, an asset build has written full size "
		f"files again. run python3 tools/cap_texture_sizes.py --apply --deploy\n{lines}")


def main():
	rules()
	cutting()
	shipped()
	print("texture sizes: rules, mip cutting and every shipped texture within its limit passed")


if __name__ == "__main__":
	main()
