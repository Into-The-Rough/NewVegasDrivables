#!/usr/bin/env python3
"""Draw the vehicle wheel's Wash icons: a bucket under three drops.

The pair follows the other wheel icons, a thin white outline when the slice is
idle and a filled white silhouette when it is highlighted, on 512 px DXT5 with
the shape in alpha."""

import subprocess
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw


ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "mod/textures/interface/drivables/vehiclewheel"
TEXCONV = Path("/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe")
SIZE = 512
SCALE = 4
LINE = 14
BANDS = (350, 420)


def band_left(y):
	#the bucket wall at height y, inset from the outline
	return 124 + (y - 286) * 32 / 196 + 26


def band_right(y):
	return 388 - (y - 286) * 32 / 196 - 26


def drop(cx, top, width, height):
	#a teardrop: a circle at the base with a point above it
	r = width / 2
	cy = top + height - r
	return (cx, top), (cx - r, cy), (cx, cy + r), (cx + r, cy), r, cy


def shape(filled):
	s = SIZE * SCALE
	mask = Image.new("L", (s, s), 0)
	draw = ImageDraw.Draw(mask)
	k = lambda *values: [v * SCALE for v in values]
	line = LINE * SCALE
	body = [k(124, 286), k(388, 286), k(356, 482), k(156, 482)]
	rim = k(104, 262, 408, 298)
	drops = [drop(168, 120, 56, 96), drop(256, 56, 72, 132), drop(344, 120, 56, 96)]
	if filled:
		draw.polygon([tuple(p) for p in body], fill=255)
		draw.rounded_rectangle(rim, radius=10 * SCALE, fill=255)
		for band in BANDS:
			draw.line([tuple(k(band_left(band), band)), tuple(k(band_right(band), band))], fill=0, width=line // 2)
		for tip, left, bottom, right, r, cy in drops:
			x, y = tip
			draw.polygon([(x * SCALE, y * SCALE), (left[0] * SCALE, cy * SCALE), (right[0] * SCALE, cy * SCALE)], fill=255)
			draw.ellipse([(x - r) * SCALE, (cy - r) * SCALE, (x + r) * SCALE, (cy + r) * SCALE], fill=255)
	else:
		draw.polygon([tuple(p) for p in body], outline=255, width=line)
		draw.rounded_rectangle(rim, radius=10 * SCALE, outline=255, width=line)
		for band in BANDS:
			draw.line([tuple(k(band_left(band), band)), tuple(k(band_right(band), band))], fill=255, width=line // 2)
		for tip, left, bottom, right, r, cy in drops:
			x, y = tip
			draw.line([(x * SCALE, y * SCALE), (left[0] * SCALE, cy * SCALE)], fill=255, width=line)
			draw.line([(x * SCALE, y * SCALE), (right[0] * SCALE, cy * SCALE)], fill=255, width=line)
			draw.arc([(x - r) * SCALE, (cy - r) * SCALE, (x + r) * SCALE, (cy + r) * SCALE], 0, 180, fill=255, width=line)
	mask = mask.resize((SIZE, SIZE), Image.Resampling.LANCZOS)
	icon = Image.new("RGBA", (SIZE, SIZE), (255, 255, 255, 0))
	icon.putalpha(mask)
	return icon


def main():
	work = ROOT / "assets/work/vehicle-wheel"
	work.mkdir(parents=True, exist_ok=True)
	out = subprocess.check_output(["wslpath", "-w", str(OUTPUT)], text=True).strip()
	for name, filled in (("wash_off", False), ("wash_on", True)):
		png = work / f"{name}.png"
		shape(filled).save(png)
		subprocess.run([str(TEXCONV), "-nologo", "-y", "-dx9", "-m", "1", "-f", "BC3_UNORM", "-o", out,
			subprocess.check_output(["wslpath", "-w", str(png)], text=True).strip()],
			check=True, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)


if __name__ == "__main__":
	main()
