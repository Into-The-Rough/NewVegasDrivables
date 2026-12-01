import argparse

import numpy as np
from PIL import Image, ImageChops, ImageDraw


def parse_args():
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--output", required=True)
	return parser.parse_args()


def trefoil(size, center, radius):
	badge = Image.new("L", size, 0)
	draw = ImageDraw.Draw(badge)
	cx, cy = center

	def disc(r, fill):
		draw.ellipse((cx - r, cy - r, cx + r, cy + r), fill=fill)

	blade = radius * 0.78
	for start in (300, 180, 60):
		draw.pieslice((cx - blade, cy - blade, cx + blade, cy + blade), start, start + 60, fill=255)
	disc(radius * 0.27, 0)
	disc(radius * 0.17, 255)
	ring = radius * 0.11
	draw.ellipse((cx - radius, cy - radius, cx + radius, cy + radius), outline=255, width=int(ring))
	return badge


def main():
	args = parse_args()
	source = Image.open(args.source).convert("RGBA")
	luma = source.convert("RGB").convert("L")
	opacity = ImageChops.multiply(luma, source.getchannel("A"))

	center = (int(source.width * 0.82), int(source.height * 0.83))
	radius = source.width * 0.15
	clear = Image.new("L", source.size, 255)
	ImageDraw.Draw(clear).ellipse(
		(center[0] - radius * 1.2, center[1] - radius * 1.2, center[0] + radius * 1.2, center[1] + radius * 1.2), fill=0)
	opacity = ImageChops.lighter(ImageChops.multiply(opacity, clear), trefoil(source.size, center, radius))

	opacity.thumbnail((112, 112), Image.Resampling.LANCZOS)
	alpha = Image.new("L", (128, 128), 0)
	alpha.paste(opacity, ((128 - opacity.width) // 2, (128 - opacity.height) // 2))
	icon = Image.new("RGBA", (128, 128), (255, 255, 255, 0))
	icon.putalpha(alpha)
	icon.save(args.output, optimize=True)
	coverage = np.asarray(alpha, np.float32).mean() / 255.0
	print(f"coolant can icon: 128x128, mean opacity {coverage:.3f} -> {args.output}")


if __name__ == "__main__":
	main()
