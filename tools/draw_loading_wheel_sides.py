"""Loading wheel side art: a dust cloud kicked off the tyre, grey and white over transparency, tinted by the menu colour in game.

usage: draw_loading_wheel_sides.py [out.dds]
drawn with the wheel on the left edge, the left side piece shows it mirrored
"""
import math
import random
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from make_loading_screens import DEFAULT_TEXCONV, normalise_header, windows_path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "mod/textures/interface/loading/drivables/loading_wheel_sides.dds"
S = 2048
SIZE = 512
# the wheel in side piece space, from the nif: centre 0.361 widths left of the piece, radius 0.4995
WCX, WCY, WR = -0.361 * S, 0.5 * S, 0.4995 * S


def grey(level, alpha=255):
	return (level, level, level, alpha)


def tyre_x(y, gap):
	dy = y - WCY
	if abs(dy) >= WR:
		return WCX + gap * S
	return WCX + math.sqrt(WR * WR - dy * dy) + gap * S


def dust():
	rng = random.Random(7)
	puffs = Image.new("RGBA", (S, S), (0, 0, 0, 0))
	draw = ImageDraw.Draw(puffs)
	start = tyre_x(0.86 * S, -0.02)
	for i in range(60):
		t = i / 59
		x = start + 0.9 * t * S + rng.uniform(-0.03, 0.03) * S
		y = (0.9 - 0.34 * t ** 0.7) * S + rng.uniform(-0.08, 0.08) * S * (0.3 + t)
		r = (0.05 + 0.11 * t) * S * rng.uniform(0.75, 1.2)
		draw.ellipse((x - r, y - r, x + r, y + r), fill=grey(int(235 - 70 * t), int(210 * (1 - t) ** 0.9 + 25)))
	puffs = puffs.filter(ImageFilter.GaussianBlur(S * 0.014))
	stones = Image.new("RGBA", (S, S), (0, 0, 0, 0))
	draw = ImageDraw.Draw(stones)
	for i in range(55):
		t = rng.random() ** 0.9
		x = start + (0.04 + 0.85 * t) * S
		y = (0.88 - 0.5 * t * rng.uniform(0.4, 1.1)) * S + rng.uniform(-0.03, 0.03) * S
		r = S * rng.uniform(0.008, 0.02) * (1 - 0.4 * t)
		draw.polygon([(x + r * math.cos(k * 2.1 + rng.random()), y + r * math.sin(k * 2.1 + rng.random())) for k in range(3)], fill=grey(250))
	image = Image.alpha_composite(puffs, stones)
	# fades out at the far end, rises from behind the tyre and clears the piece's bottom edge
	x = np.arange(S, dtype=np.float32)[None, :]
	y = np.arange(S, dtype=np.float32)[:, None]
	edge = np.maximum(WCX + np.sqrt(np.clip(WR * WR - (y - WCY) ** 2, 0, None)) - 0.02 * S, 0.02 * S)
	mask = np.clip(1 - (x / S - 0.65) / 0.35, 0, 1)
	mask = mask * np.clip((x - edge + 0.02 * S) / (0.08 * S), 0, 1)
	mask = mask * np.clip((S * 0.985 - y) / (0.05 * S), 0, 1)
	alpha = np.asarray(image.getchannel("A"), np.float32) * mask
	image.putalpha(Image.fromarray(alpha.astype(np.uint8), "L"))
	return image


def to_dds(png, out):
	with tempfile.TemporaryDirectory() as temp:
		result = subprocess.run([str(DEFAULT_TEXCONV), "-nologo", "-y", "-m", "1", "-f", "BC3_UNORM",
			"-o", windows_path(temp), windows_path(png)], capture_output=True, text=True)
		generated = list(Path(temp).iterdir())
		if result.returncode or len(generated) != 1:
			sys.exit(f"texconv failed:\n{result.stdout}{result.stderr}")
		out.write_bytes(normalise_header(generated[0].read_bytes()))


def main(out):
	image = dust().resize((SIZE, SIZE), Image.LANCZOS)
	with tempfile.TemporaryDirectory() as temp:
		png = Path(temp) / "loading_wheel_sides.png"
		image.save(png)
		to_dds(png, out)
	print("wrote", out)


if __name__ == "__main__":
	main(Path(sys.argv[1]) if len(sys.argv) > 1 else OUT)
