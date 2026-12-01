#!/usr/bin/env python3

import argparse
import subprocess
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw


ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "mod/textures/interface/drivables/map"
PREVIEW = ROOT / "assets/work/map-icons"
DEFAULT_TEXCONV = Path("/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe")
SIZE = 128
SS = 4
#horse head facing left in a 0..100 box, smoothed as a closed catmull-rom loop
HEAD = (
	(58, 0), (64, 10), (70, 16), (84, 26), (94, 44), (99, 66), (100, 100), (58, 100), (56, 84), (56, 68), (44, 72),
	(28, 82), (16, 90), (8, 87), (3, 79), (2, 70), (8, 60), (22, 44), (36, 28), (46, 16), (52, 8),
)


def scaled(box):
	return [v * SS for v in box]


def canvas():
	mask = Image.new("L", (SIZE * SS, SIZE * SS), 0)
	return mask, ImageDraw.Draw(mask)


def spline(points, steps=12):
	out = []
	n = len(points)
	for i in range(n):
		p0, p1, p2, p3 = points[i - 1], points[i], points[(i + 1) % n], points[(i + 2) % n]
		for step in range(steps):
			t = step / steps
			out.append(tuple(0.5 * (2 * p1[j] + (p2[j] - p0[j]) * t + (2 * p0[j] - 5 * p1[j] + 4 * p2[j] - p3[j]) * t * t
				+ (3 * p1[j] - p0[j] - 3 * p2[j] + p3[j]) * t * t * t) for j in (0, 1)))
	return out


def hitching_post():
	mask, draw = canvas()
	draw.polygon(scaled((64, 2, 126, 64, 64, 126, 2, 64)), fill=255)
	for left in (40, 78.4):
		draw.rectangle(scaled((left, 40.8, left + 9.6, 96)), fill=0)
	draw.rectangle(scaled((34, 48, 94, 57.6)), fill=0)
	return mask


def horse():
	mask, draw = canvas()
	draw.ellipse(scaled((4, 4, 124, 124)), fill=255)
	head = [((22 + x * 0.84) * SS, (18 + y * 0.84) * SS) for x, y in spline(HEAD)]
	draw.polygon(head, fill=0)
	draw.ellipse(scaled((60.2, 39.4, 66.8, 46.0)), fill=255)
	return mask


ICONS = {"hitching_post": hitching_post, "horse": horse}


def icon(draw):
	image = Image.new("RGBA", (SIZE, SIZE), (255, 255, 255, 0))
	image.putalpha(draw().resize((SIZE, SIZE), Image.Resampling.LANCZOS))
	return image


def windows_path(path):
	return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()


def convert_dds(texconv, png, destination):
	destination.parent.mkdir(parents=True, exist_ok=True)
	with tempfile.TemporaryDirectory() as directory:
		temp = Path(directory)
		subprocess.run([
			str(texconv), "-nologo", "-y", "-dx9", "-m", "0",
			"-f", "BC3_UNORM", "-sepalpha", "-o", windows_path(temp),
			windows_path(png),
		], check=True, capture_output=True)
		destination.write_bytes((temp / (png.stem + ".dds")).read_bytes())


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--texconv", type=Path, default=DEFAULT_TEXCONV)
	args = parser.parse_args()
	PREVIEW.mkdir(parents=True, exist_ok=True)
	for name, draw in ICONS.items():
		preview = PREVIEW / f"{name}.png"
		icon(draw).save(preview)
		convert_dds(args.texconv, preview, OUTPUT / f"{name}.dds")
		print(f"wrote {(OUTPUT / name).relative_to(ROOT)}.dds")

if __name__ == "__main__":
	main()
